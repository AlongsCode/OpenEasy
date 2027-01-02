#pragma once

// 分文件链接段自动收集：每个命令/类型/常量用固定 0-based 槽位号，在首次 GetNewInf() 时惰性组装。
// 重复槽位在链接期报错（LNK2005），删除文件后的空槽填充隐藏占位项；静态构建省略元数据段以支持按文件裁剪。

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <span>
#include <vector>

#include "../abi.hpp"
#include "cmd_builders.hpp"

#if defined(_MSC_VER)
#pragma section(".edkc$a", read)
#pragma section(".edkc$m", read)
#pragma section(".edkc$z", read)
#pragma section(".edkt$a", read)
#pragma section(".edkt$m", read)
#pragma section(".edkt$z", read)
#pragma section(".edkk$a", read)
#pragma section(".edkk$m", read)
#pragma section(".edkk$z", read)
#define EDK_SEC_CMD_BEGIN __declspec(allocate(".edkc$a"))
#define EDK_SEC_CMD_ITEM  __declspec(allocate(".edkc$m"))
#define EDK_SEC_CMD_END   __declspec(allocate(".edkc$z"))
#define EDK_SEC_TYP_BEGIN __declspec(allocate(".edkt$a"))
#define EDK_SEC_TYP_ITEM  __declspec(allocate(".edkt$m"))
#define EDK_SEC_TYP_END   __declspec(allocate(".edkt$z"))
#define EDK_SEC_CST_BEGIN __declspec(allocate(".edkk$a"))
#define EDK_SEC_CST_ITEM  __declspec(allocate(".edkk$m"))
#define EDK_SEC_CST_END   __declspec(allocate(".edkk$z"))
#if !defined(_WIN64)
#define EDK_KEEP_C_SYM(SYM) __pragma(comment(linker, "/INCLUDE:_" EDK_PP_STR(SYM)))
#else
#define EDK_KEEP_C_SYM(SYM) __pragma(comment(linker, "/INCLUDE:" EDK_PP_STR(SYM)))
#endif
#elif defined(__ELF__)
// ELF sorts writable relocations separately from read-only markers. Use one
// pointer section per record kind and let the linker supply its actual bounds.
#define EDK_ELF_SLOTS(NAME) __attribute__((section(NAME), used, aligned(sizeof(void*))))
#define EDK_SEC_CMD_ITEM EDK_ELF_SLOTS("edkc")
#define EDK_SEC_TYP_ITEM EDK_ELF_SLOTS("edkt")
#define EDK_SEC_CST_ITEM EDK_ELF_SLOTS("edkk")
#define EDK_KEEP_C_SYM(SYM)
#else
#define EDK_SEC_CMD_BEGIN __attribute__((section(".edkc.a"), used))
#define EDK_SEC_CMD_ITEM  __attribute__((section(".edkc.m"), used))
#define EDK_SEC_CMD_END   __attribute__((section(".edkc.z"), used))
#define EDK_SEC_TYP_BEGIN __attribute__((section(".edkt.a"), used))
#define EDK_SEC_TYP_ITEM  __attribute__((section(".edkt.m"), used))
#define EDK_SEC_TYP_END   __attribute__((section(".edkt.z"), used))
#define EDK_SEC_CST_BEGIN __attribute__((section(".edkk.a"), used))
#define EDK_SEC_CST_ITEM  __attribute__((section(".edkk.m"), used))
#define EDK_SEC_CST_END   __attribute__((section(".edkk.z"), used))
#define EDK_KEEP_C_SYM(SYM)
#endif

namespace edk::modular {

struct cmd_record {
    std::int32_t slot_id;
    std::int32_t owner_type_id; // -1 for global commands; >=0 for object methods
    cmd_slot     slot;
};

struct type_record {
    std::int32_t            type_id;
    abi::lib_data_type_info info;
};

struct const_record {
    std::int32_t        const_id;
    abi::lib_const_info info;
};

inline void EDK_CDECL tombstone_noop(abi::mdata_inf*, std::int32_t, abi::mdata_inf*) noexcept {}

inline constexpr abi::lib_info make_library_info(const library_meta& meta, std::int32_t cat_count,
                                                const char* cat_szz, abi::pfn_notify_lib_t notify_fn) noexcept {
    return {
        .m_dwLibFormatVer = abi::lib_format_ver,
        .m_szGuid = meta.guid,
        .m_nMajorVersion = meta.major_ver,
        .m_nMinorVersion = meta.minor_ver,
        .m_nBuildNumber = meta.build_num,
        .m_nRqSysMajorVer = abi::kOpenEasySystemMajorVer,
        .m_nRqSysMinorVer = abi::kOpenEasySystemMinorVer,
        .m_nRqSysKrnlLibMajorVer = kErtMajorVer,
        .m_nRqSysKrnlLibMinorVer = kErtMinorVer,
        .m_szName = meta.name,
        .m_nLanguage = meta.language,
        .m_szExplain = meta.explain,
        .m_dwState = static_cast<abi::LibState>(abi::lib_os(meta.os) | meta.flags),
        .m_szAuthor = meta.author,
        .m_szZipCode = "",
        .m_szAddress = "",
        .m_szPhoto = "",
        .m_szFax = "",
        .m_szEmail = meta.email,
        .m_szHomePage = meta.homepage,
        .m_szOther = meta.other,
        .m_nCategoryCount = cat_count,
        .m_szzCategory = cat_szz,
        .m_pfnNotify = notify_fn,
    };
}

struct assembled_library {
    std::vector<abi::cmd_info>           cmd_infos;
    std::vector<abi::pfn_execute_cmd_t>  cmd_funcs;
    std::vector<const char*>             cmd_syms;
    std::vector<abi::lib_data_type_info> types;
    std::vector<std::vector<std::int32_t>> type_method_indices;
    std::vector<abi::lib_const_info>     consts;
    abi::lib_info                        lib_info{};
    bool                                 initialized = false;

    // Optional registration argument for a library whose shared desktop API also
    // runs on another target. Only extend the collected, writable descriptors.
    // Single-OS entries, tombstones and component properties/events stay explicit.
    void extend_common_targets(abi::OsFlag target = {}) {
        const auto extra = abi::Raw(target) & abi::os_all;
        if (!extra) return;
        constexpr auto common = abi::os_win | abi::os_linux;
        lib_info.m_dwState = static_cast<abi::LibState>(abi::Raw(lib_info.m_dwState) | extra);
        for (auto& cmd : cmd_infos) {
            const auto flags = abi::Raw(cmd.m_wState);
            if ((flags & abi::cmd_os(common)) == abi::cmd_os(common))
                cmd.m_wState = static_cast<abi::CommandState>(flags | abi::cmd_os(extra));
        }
        for (auto& type : types) {
            const auto flags = abi::Raw(type.m_dwState);
            if ((flags & (common | abi::ldt_win_unit)) == common)
                type.m_dwState = static_cast<abi::DataTypeState>(flags | abi::dt_os(extra));
        }
    }

    void assemble(
        const library_meta& meta,
        std::int32_t cat_count,
        const char* cat_szz,
        abi::pfn_notify_lib_t notify_fn,
        const cmd_record* const* cmd_begin, const cmd_record* const* cmd_end,
        const type_record* const* typ_begin, const type_record* const* typ_end,
        const const_record* const* cst_begin, const const_record* const* cst_end)
    {
        assemble(make_library_info(meta, cat_count, cat_szz, notify_fn),
                 cmd_begin, cmd_end, typ_begin, typ_end, cst_begin, cst_end);
    }

    void assemble(
        const abi::lib_info& base,
        const cmd_record* const* cmd_begin, const cmd_record* const* cmd_end,
        const type_record* const* typ_begin, const type_record* const* typ_end,
        const const_record* const* cst_begin, const const_record* const* cst_end)
    {
        if (initialized) return;

        const auto os = abi::Raw(base.m_dwState) & abi::os_all;
        auto scan_section = [](const void* begin_sentinel, const void* end_sentinel, auto&& visitor) {
            // COFF starts with a null marker. ELF starts with the first slot.
            auto cur = reinterpret_cast<std::uintptr_t>(begin_sentinel);
            const auto stop = reinterpret_cast<std::uintptr_t>(end_sentinel);
            for (; cur + sizeof(void*) <= stop; cur += sizeof(void*)) {
                const void* ptr = nullptr;
                std::memcpy(&ptr, reinterpret_cast<const void*>(cur), sizeof(void*));
                if (ptr) visitor(ptr);
            }
        };

        // 1. Collect commands into permanent dense slot table (gaps -> hidden tombstones)
        std::int32_t max_cmd_id = (std::max)(0, base.m_nCmdCount) - 1;
        scan_section(cmd_begin, cmd_end, [&](const void* p) {
            const auto* rec = static_cast<const cmd_record*>(p);
            if (rec->slot_id > max_cmd_id) max_cmd_id = rec->slot_id;
        });
        const std::size_t cmd_n = (max_cmd_id >= 0) ? static_cast<std::size_t>(max_cmd_id + 1) : 0u;
        const abi::cmd_info tomb_info{
            "_retired", "_edk_tombstone", "", 1,
            static_cast<abi::CommandState>(abi::cmd_os(os)) | abi::CommandState::Hidden | abi::CommandState::Error,
            abi::sdt_null, 0, abi::level::simple, 0, 0, 0, nullptr
        };
        cmd_infos.assign(cmd_n, tomb_info);
        cmd_funcs.assign(cmd_n, &tombstone_noop);
        cmd_syms.assign(cmd_n, "_edk_tombstone");

        std::int32_t max_type_id = (std::max)(0, base.m_nDataTypeCount) - 1;
        scan_section(typ_begin, typ_end, [&](const void* p) {
            const auto* rec = static_cast<const type_record*>(p);
            if (rec->type_id > max_type_id) max_type_id = rec->type_id;
        });
        scan_section(cmd_begin, cmd_end, [&](const void* p) {
            const auto& rec = *static_cast<const cmd_record*>(p);
            if (rec.slot_id >= 0) {
                const auto idx = static_cast<std::size_t>(rec.slot_id);
                cmd_infos[idx] = rec.slot.info;
                cmd_funcs[idx] = rec.slot.func;
                cmd_syms[idx]  = rec.slot.symbol;
            }
            if (rec.owner_type_id > max_type_id)
                max_type_id = rec.owner_type_id;
        });

        // 2. Collect data types & auto-attach all member methods sorted by slot_id
        const std::size_t typ_n = (max_type_id >= 0) ? static_cast<std::size_t>(max_type_id + 1) : 0u;
        const abi::lib_data_type_info tomb_type{
            "_retired_type", "_retired_type", "", 0, nullptr,
            static_cast<abi::DataTypeState>(abi::dt_os(os)) | abi::DataTypeState::Hidden | abi::DataTypeState::Error,
            0, 0, nullptr, 0, nullptr, nullptr, 0, nullptr
        };
        types.assign(typ_n, tomb_type);
        type_method_indices.assign(typ_n, {});
        scan_section(typ_begin, typ_end, [&](const void* p) {
            const auto* rec = static_cast<const type_record*>(p);
            if (rec->type_id >= 0)
                types[static_cast<std::size_t>(rec->type_id)] = rec->info;
        });
        scan_section(cmd_begin, cmd_end, [&](const void* p) {
            const auto* rec = static_cast<const cmd_record*>(p);
            if (rec->owner_type_id >= 0 && rec->slot_id >= 0)
                type_method_indices[static_cast<std::size_t>(rec->owner_type_id)].push_back(rec->slot_id);
        });
        for (std::size_t ti = 0; ti < typ_n; ++ti) {
            auto& methods = type_method_indices[ti];
            if (methods.empty()) continue;
            std::sort(methods.begin(), methods.end());

            auto& type = types[ti];
            if (type.m_nCmdCount > 0 && type.m_pnCmdsIndex) {
                const auto original = std::span(type.m_pnCmdsIndex, static_cast<std::size_t>(type.m_nCmdCount));
                std::erase_if(methods, [&](std::int32_t id) {
                    return std::find(original.begin(), original.end(), id) != original.end();
                });
                methods.insert(methods.begin(), original.begin(), original.end());
            }
            type.m_nCmdCount = static_cast<std::int32_t>(methods.size());
            type.m_pnCmdsIndex = methods.data();
        }

        // 3. Collect constants into dense slot table
        std::int32_t max_cst_id = (std::max)(0, base.m_nLibConstCount) - 1;
        scan_section(cst_begin, cst_end, [&](const void* p) {
            const auto* rec = static_cast<const const_record*>(p);
            if (rec->const_id > max_cst_id) max_cst_id = rec->const_id;
        });
        const std::size_t cst_n = (max_cst_id >= 0) ? static_cast<std::size_t>(max_cst_id + 1) : 0u;
        const abi::lib_const_info tomb_const{ "", "", "", 1, abi::ConstType::Null, nullptr, 0.0 };
        consts.assign(cst_n, tomb_const);
        scan_section(cst_begin, cst_end, [&](const void* p) {
            const auto* rec = static_cast<const const_record*>(p);
            if (rec->const_id >= 0)
                consts[static_cast<std::size_t>(rec->const_id)] = rec->info;
        });

        // 4. Populate LIB_INFO
        lib_info = base;
        lib_info.m_nDataTypeCount = static_cast<std::int32_t>(types.size());
        lib_info.m_pDataType = types.empty() ? nullptr : types.data();
        lib_info.m_nCmdCount = static_cast<std::int32_t>(cmd_infos.size());
        lib_info.m_pBeginCmdInfo = cmd_infos.empty() ? nullptr : cmd_infos.data();
        lib_info.m_pCmdsFunc = cmd_funcs.empty() ? nullptr : cmd_funcs.data();
        lib_info.m_nLibConstCount = static_cast<std::int32_t>(consts.size());
        lib_info.m_pLibConst = consts.empty() ? nullptr : consts.data();
        initialized = true;
    }
};

} // namespace edk::modular

// ---- Internal registration helpers (omitted in __E_STATIC_LIB builds) ----
#ifdef __E_STATIC_LIB
#define EDK_REG_CMD_RECORD(LIB_STEM, SLOT_ID, OWNER_TYPE_ID, SLOT_EXPR)
#define EDK_REG_TYPE_RECORD(LIB_STEM, TYPE_ID, INFO_EXPR)
#define EDK_REG_CONST_RECORD(LIB_STEM, CONST_ID, INFO_EXPR)
#else
#define EDK_REG_CMD_RECORD(LIB_STEM, SLOT_ID, OWNER_TYPE_ID, SLOT_EXPR)                                 \
    static_assert((SLOT_ID) >= 0, "EDK command slot ID must be >= 0");                                  \
    static constexpr ::edk::modular::cmd_record EDK_PP_CAT(edk_crec_##LIB_STEM##_, SLOT_ID) = {         \
        static_cast<std::int32_t>(SLOT_ID), static_cast<std::int32_t>(OWNER_TYPE_ID), (SLOT_EXPR)       \
    };                                                                                                  \
    extern "C" EDK_SEC_CMD_ITEM const ::edk::modular::cmd_record* const                                 \
        EDK_PP_CAT(edk_cslot_##LIB_STEM##_, SLOT_ID) = &EDK_PP_CAT(edk_crec_##LIB_STEM##_, SLOT_ID);    \
    EDK_KEEP_C_SYM(EDK_PP_CAT(edk_cslot_##LIB_STEM##_, SLOT_ID))

#define EDK_REG_TYPE_RECORD(LIB_STEM, TYPE_ID, INFO_EXPR)                                               \
    static_assert((TYPE_ID) >= 0, "EDK type ID must be >= 0");                                          \
    static const ::edk::modular::type_record EDK_PP_CAT(edk_trec_##LIB_STEM##_, TYPE_ID) = {             \
        static_cast<std::int32_t>(TYPE_ID), (INFO_EXPR)                                                 \
    };                                                                                                  \
    extern "C" EDK_SEC_TYP_ITEM const ::edk::modular::type_record* const                                \
        EDK_PP_CAT(edk_tslot_##LIB_STEM##_, TYPE_ID) = &EDK_PP_CAT(edk_trec_##LIB_STEM##_, TYPE_ID);    \
    EDK_KEEP_C_SYM(EDK_PP_CAT(edk_tslot_##LIB_STEM##_, TYPE_ID))

#define EDK_REG_CONST_RECORD(LIB_STEM, CONST_ID, INFO_EXPR)                                             \
    static_assert((CONST_ID) >= 0, "EDK const ID must be >= 0");                                        \
    static constexpr ::edk::modular::const_record EDK_PP_CAT(edk_krec_##LIB_STEM##_, CONST_ID) = {      \
        static_cast<std::int32_t>(CONST_ID), (INFO_EXPR)                                                \
    };                                                                                                  \
    extern "C" EDK_SEC_CST_ITEM const ::edk::modular::const_record* const                               \
        EDK_PP_CAT(edk_kslot_##LIB_STEM##_, CONST_ID) = &EDK_PP_CAT(edk_krec_##LIB_STEM##_, CONST_ID);  \
    EDK_KEEP_C_SYM(EDK_PP_CAT(edk_kslot_##LIB_STEM##_, CONST_ID))
#endif

// ---- Public Per-File Registration Macros ----

#ifdef __E_STATIC_LIB
#define EDK_DETAIL_NAMED_CMD_METADATA(LIB_STEM, SLOT_ID, C_SYMBOL, CPP_FN, COMMAND_DESC, ...)
#else
#define EDK_DETAIL_NAMED_CMD_METADATA(LIB_STEM, SLOT_ID, C_SYMBOL, CPP_FN, COMMAND_DESC, ...)            \
    namespace {                                                                                       \
        constexpr auto EDK_PP_CAT(edk_named_args_, C_SYMBOL) =                                         \
            ::edk::make_arg_infos<&CPP_FN>(::edk::make_arg_desc_array(__VA_ARGS__));                    \
    }                                                                                                 \
    EDK_REG_CMD_RECORD(LIB_STEM, SLOT_ID, -1, (::edk::cmd_slot{                                         \
        ::edk::make_cmd_info<&CPP_FN>((COMMAND_DESC), EDK_PP_CAT(edk_named_args_, C_SYMBOL).data()),     \
        &::C_SYMBOL, EDK_PP_STR(C_SYMBOL)                                                              \
    }))
#endif

// Register a typed command under the original C linkage name.
#define EDK_DEFINE_NAMED_CMD(LIB_STEM, SLOT_ID, C_SYMBOL, CPP_FN, COMMAND_DESC, ...)                     \
    EDK_DETAIL_CMD_ENTRY(C_SYMBOL, ::edk::detail::invoke_thunk<&CPP_FN>)                                \
    EDK_DETAIL_NAMED_CMD_METADATA(LIB_STEM, SLOT_ID, C_SYMBOL, CPP_FN, COMMAND_DESC, __VA_ARGS__)

// Register an existing ABI layout and forward through its original C linkage name.
#define EDK_DEFINE_NAMED_RAW_CMD(LIB_STEM, SLOT_ID, C_SYMBOL, ABI_FN, INFO_EXPR)                         \
    EDK_DETAIL_CMD_ENTRY(C_SYMBOL, ABI_FN)                                                             \
    EDK_REG_CMD_RECORD(LIB_STEM, SLOT_ID, -1, (::edk::cmd_slot{(INFO_EXPR), &::C_SYMBOL,                 \
                                                              EDK_PP_STR(C_SYMBOL)}))

// Define & auto-register a global command with explicit OS mask at permanent index SLOT_ID.
#define EDK_DEFINE_CMD_OS(LIB_STEM, SLOT_ID, OS_MASK, CPP_FN, CN_NAME, EXPLAIN, CATEGORY, ...)          \
    EDK_CMD_OS(LIB_STEM, OS_MASK, CPP_FN, CN_NAME, EXPLAIN, CATEGORY, __VA_ARGS__)                      \
    EDK_REG_CMD_RECORD(LIB_STEM, SLOT_ID, -1, EDK_SLOT(LIB_STEM, CPP_FN))

// Define & auto-register a raw MDATA_INF command (for polymorphic SDT_ALL returns / mutable array vars).
#define EDK_DEFINE_RAW_CMD_OS(LIB_STEM, SLOT_ID, OS_MASK, FN_NAME, CN_NAME, EXPLAIN, CATEGORY,          \
                              EXTRA_FLAGS, RET_TYPE, ARGS_ARR)                                          \
    extern "C" void EDK_CDECL EDK_PP_CAT(LIB_STEM, _##FN_NAME)(                                         \
        ::edk::abi::mdata_inf* pRetData, std::int32_t nArgCount, ::edk::abi::mdata_inf* pArgInf);       \
    namespace edk_cmd_meta_##LIB_STEM {                                                                 \
        inline constexpr ::edk::cmd_slot EDK_PP_CAT(slot_, FN_NAME) = {                                 \
            ::edk::abi::cmd_info{                                                                       \
                CN_NAME,                                                                                \
                EDK_PP_STR(EDK_PP_CAT(LIB_STEM, _##FN_NAME)),                                           \
                EXPLAIN,                                                                                \
                static_cast<std::int16_t>(CATEGORY),                                                    \
                static_cast<::edk::abi::CommandState>(::edk::abi::cmd_os(OS_MASK) | (EXTRA_FLAGS)),     \
                (RET_TYPE),                                                                             \
                0,                                                                                      \
                ::edk::abi::level::simple,                                                              \
                0, 0,                                                                                   \
                static_cast<std::int32_t>((ARGS_ARR).size()),                                           \
                (ARGS_ARR).empty() ? nullptr : (ARGS_ARR).data()                                        \
            },                                                                                          \
            &EDK_PP_CAT(LIB_STEM, _##FN_NAME),                                                          \
            EDK_PP_STR(EDK_PP_CAT(LIB_STEM, _##FN_NAME))                                                \
        };                                                                                              \
    }                                                                                                   \
    EDK_REG_CMD_RECORD(LIB_STEM, SLOT_ID, -1, EDK_SLOT(LIB_STEM, FN_NAME))

// Define & auto-register a global command at permanent index SLOT_ID.
#define EDK_DEFINE_CMD(LIB_STEM, SLOT_ID, CPP_FN, CN_NAME, EXPLAIN, CATEGORY, ...)                      \
    EDK_DEFINE_CMD_OS(LIB_STEM, SLOT_ID, ::edk::abi::os_win, CPP_FN, CN_NAME, EXPLAIN, CATEGORY, __VA_ARGS__)

// Define and register a member method at fixed index SLOT_ID, attached to OWNER_TYPE_ID.
#define EDK_DEFINE_METHOD(LIB_STEM, SLOT_ID, OWNER_TYPE_ID, CPP_FN, CN_NAME, EXPLAIN, ...)              \
    EDK_METHOD(LIB_STEM, CPP_FN, CN_NAME, EXPLAIN, __VA_ARGS__)                                         \
    EDK_REG_CMD_RECORD(LIB_STEM, SLOT_ID, OWNER_TYPE_ID, EDK_SLOT(LIB_STEM, CPP_FN))

// Register one lifecycle command at its permanent slot, including when split across files.
#define EDK_DEFINE_CLASS_CTOR(LIB_STEM, SLOT_ID, TYPE_ID, TAG, CPP_CLASS)                               \
    EDK_DETAIL_CLASS_CTOR(LIB_STEM, TAG, CPP_CLASS)                                                     \
    EDK_REG_CMD_RECORD(LIB_STEM, SLOT_ID, TYPE_ID, EDK_SLOT(LIB_STEM, TAG##_ctor))

#define EDK_DEFINE_CLASS_COPY(LIB_STEM, SLOT_ID, TYPE_ID, TAG, CPP_CLASS)                               \
    EDK_DETAIL_CLASS_COPY(LIB_STEM, TAG, CPP_CLASS, TYPE_ID)                                            \
    EDK_REG_CMD_RECORD(LIB_STEM, SLOT_ID, TYPE_ID, EDK_SLOT(LIB_STEM, TAG##_copy))

#define EDK_DEFINE_CLASS_DTOR(LIB_STEM, SLOT_ID, TYPE_ID, TAG, CPP_CLASS)                               \
    EDK_DETAIL_CLASS_DTOR(LIB_STEM, TAG, CPP_CLASS)                                                     \
    EDK_REG_CMD_RECORD(LIB_STEM, SLOT_ID, TYPE_ID, EDK_SLOT(LIB_STEM, TAG##_dtor))

// Register a class descriptor with its existing method order, independently of its commands.
#define EDK_DEFINE_CLASS_TYPE(LIB_STEM, TYPE_ID, CN_NAME, EG_NAME, EXPLAIN, ...)                        \
    EDK_REG_TYPE_RECORD(LIB_STEM, TYPE_ID,                                                              \
        ::edk::class_type(CN_NAME, EG_NAME, EXPLAIN, __VA_ARGS__))

// Define & auto-register a C++ class data type and all its lifecycle commands in one file.
#define EDK_DEFINE_CLASS(LIB_STEM, TYPE_ID, CTOR_ID, COPY_ID, DTOR_ID, TAG, CPP_CLASS, CN_NAME, EXPLAIN) \
    EDK_DEFINE_CLASS_CTOR(LIB_STEM, CTOR_ID, TYPE_ID, TAG, CPP_CLASS)                                    \
    EDK_DEFINE_CLASS_COPY(LIB_STEM, COPY_ID, TYPE_ID, TAG, CPP_CLASS)                                    \
    EDK_DEFINE_CLASS_DTOR(LIB_STEM, DTOR_ID, TYPE_ID, TAG, CPP_CLASS)                                    \
    EDK_DEFINE_CLASS_TYPE(LIB_STEM, TYPE_ID, CN_NAME, #CPP_CLASS, EXPLAIN, (std::array<std::int32_t, 0>{}))

// Define & auto-register an enum data type at permanent TYPE_ID.
#define EDK_DEFINE_ENUM(LIB_STEM, TYPE_ID, CN_NAME, EG_NAME, EXPLAIN, ...)                              \
    EDK_REG_TYPE_RECORD(LIB_STEM, TYPE_ID,                                                              \
        ::edk::enum_type(CN_NAME, EG_NAME, EXPLAIN, __VA_ARGS__))

// Define & auto-register library constants at permanent CONST_ID.
#define EDK_DEFINE_CONST_NUM(LIB_STEM, CONST_ID, CN_NAME, EG_NAME, VAL, EXPLAIN)                        \
    EDK_REG_CONST_RECORD(LIB_STEM, CONST_ID, ::edk::const_num(CN_NAME, EG_NAME, VAL, EXPLAIN))
#define EDK_DEFINE_CONST_BOOL(LIB_STEM, CONST_ID, CN_NAME, EG_NAME, VAL, EXPLAIN)                       \
    EDK_REG_CONST_RECORD(LIB_STEM, CONST_ID, ::edk::const_bool(CN_NAME, EG_NAME, VAL, EXPLAIN))
#define EDK_DEFINE_CONST_TEXT(LIB_STEM, CONST_ID, CN_NAME, EG_NAME, VAL, EXPLAIN)                       \
    EDK_REG_CONST_RECORD(LIB_STEM, CONST_ID, ::edk::const_text(CN_NAME, EG_NAME, VAL, EXPLAIN))

// Publish an ABI library header with command, type and constant tables collected from all translation units.
#ifdef __E_STATIC_LIB
#define EDK_DEFINE_SCANNED_GETNEWINF(LIB_STEM, BASE_INFO, ...)

#define EDK_AUTO_LIBRARY(LIB_STEM, META, CATS, USER_NOTIFY_HOOK)                                        \
    extern "C" ::edk::abi::notify_ret_t EDK_WINAPI EDK_PP_CAT(LIB_STEM, _ProcessNotifyLib)(             \
        ::edk::abi::NotifyLib nMsg, ::edk::abi::notify_param_t dwParam1, ::edk::abi::notify_param_t dwParam2) { \
        switch (nMsg) {                                                                                 \
        case ::edk::abi::NotifyLib::SysNotifyFunction:                                                  \
            ::edk::host::set_notify_sys(reinterpret_cast<::edk::abi::pfn_notify_sys_t>(dwParam1));      \
            return ::edk::abi::nr_ok;                                                                   \
        default:                                                                                        \
            return ::edk::detail::dispatch_user_notify((USER_NOTIFY_HOOK), nMsg, dwParam1, dwParam2);   \
        }                                                                                               \
    }
#else
#if defined(__ELF__)
// Keep a null slot for empty collections. Hidden bounds stay local to each DSO.
#define EDK_ELF_TABLE(SECTION, KIND, ATTR)                                                             \
    extern "C" {                                                                                       \
        extern const ::edk::modular::KIND* const __start_##SECTION[] __attribute__((visibility("hidden")));\
        extern const ::edk::modular::KIND* const __stop_##SECTION[] __attribute__((visibility("hidden")));\
    }                                                                                                  \
    ATTR static const ::edk::modular::KIND* const empty_##SECTION = nullptr;
#define EDK_SCANNED_TABLES                                                                             \
    EDK_ELF_TABLE(edkc, cmd_record, EDK_SEC_CMD_ITEM)                                                  \
    EDK_ELF_TABLE(edkt, type_record, EDK_SEC_TYP_ITEM)                                                 \
    EDK_ELF_TABLE(edkk, const_record, EDK_SEC_CST_ITEM)
#define EDK_SCANNED_RANGES __start_edkc, __stop_edkc, __start_edkt, __stop_edkt, __start_edkk, __stop_edkk
#else
#define EDK_SCANNED_TABLES \
        inline constexpr ::edk::modular::cmd_record   s_cmd_sentinel{ -1, -1, {} };                     \
        inline constexpr ::edk::modular::type_record  s_typ_sentinel{ -1, {} };                         \
        inline constexpr ::edk::modular::const_record s_cst_sentinel{ -1, {} };                         \
        EDK_SEC_CMD_BEGIN static const ::edk::modular::cmd_record*   const g_cmd_begin = nullptr;       \
        EDK_SEC_CMD_END   static const ::edk::modular::cmd_record*   const g_cmd_end   = &s_cmd_sentinel; \
        EDK_SEC_TYP_BEGIN static const ::edk::modular::type_record*  const g_typ_begin = nullptr;       \
        EDK_SEC_TYP_END   static const ::edk::modular::type_record*  const g_typ_end   = &s_typ_sentinel; \
        EDK_SEC_CST_BEGIN static const ::edk::modular::const_record* const g_cst_begin = nullptr;       \
        EDK_SEC_CST_END   static const ::edk::modular::const_record* const g_cst_end   = &s_cst_sentinel;
#define EDK_SCANNED_RANGES &g_cmd_begin, &g_cmd_end, &g_typ_begin, &g_typ_end, &g_cst_begin, &g_cst_end
#endif

#define EDK_DEFINE_SCANNED_GETNEWINF(LIB_STEM, BASE_INFO, ...)                                          \
    namespace edk_auto_##LIB_STEM {                                                                     \
        EDK_SCANNED_TABLES                                                                             \
        static ::edk::modular::assembled_library& ensure_ready() {                                      \
            static auto state = [] {                                                                   \
                ::edk::modular::assembled_library collected;                                           \
                collected.assemble((BASE_INFO), EDK_SCANNED_RANGES);                                  \
                collected.extend_common_targets(__VA_ARGS__);                                         \
                return collected;                                                                      \
            }();                                                                                       \
            return state;                                                                              \
        }                                                                                               \
    }                                                                                                   \
    EDK_DEFINE_AUTO_GETNEWINF_IMPL(LIB_STEM)

#define EDK_AUTO_LIBRARY(LIB_STEM, META, CATS, USER_NOTIFY_HOOK)                                        \
    extern "C" ::edk::abi::notify_ret_t EDK_WINAPI EDK_PP_CAT(LIB_STEM, _ProcessNotifyLib)(             \
        ::edk::abi::NotifyLib, ::edk::abi::notify_param_t, ::edk::abi::notify_param_t);                  \
    EDK_DEFINE_SCANNED_GETNEWINF(LIB_STEM, (::edk::modular::make_library_info(                           \
        (META), (CATS).count, (CATS).data(), &EDK_PP_CAT(LIB_STEM, _ProcessNotifyLib))))                \
    extern "C" ::edk::abi::notify_ret_t EDK_WINAPI EDK_PP_CAT(LIB_STEM, _ProcessNotifyLib)(             \
        ::edk::abi::NotifyLib nMsg, ::edk::abi::notify_param_t dwParam1, ::edk::abi::notify_param_t dwParam2) { \
        switch (nMsg) {                                                                                 \
        case ::edk::abi::NotifyLib::SysNotifyFunction:                                                  \
            ::edk::host::set_notify_sys(reinterpret_cast<::edk::abi::pfn_notify_sys_t>(dwParam1));      \
            return ::edk::abi::nr_ok;                                                                   \
        case ::edk::abi::NotifyLib::GetCmdFuncNames:                                                    \
            return reinterpret_cast<::edk::abi::notify_ret_t>(                                          \
                edk_auto_##LIB_STEM::ensure_ready().cmd_syms.data());                                   \
        case ::edk::abi::NotifyLib::GetNotifyLibFuncName:                                               \
            return reinterpret_cast<::edk::abi::notify_ret_t>(                                          \
                EDK_PP_STR(EDK_PP_CAT(LIB_STEM, _ProcessNotifyLib)));                                   \
        case ::edk::abi::NotifyLib::GetDependentLibs:                                                   \
            return reinterpret_cast<::edk::abi::notify_ret_t>((META).depend_libs);                      \
        default:                                                                                        \
            return ::edk::detail::dispatch_user_notify((USER_NOTIFY_HOOK), nMsg, dwParam1, dwParam2);   \
        }                                                                                               \
    }

#if defined(_MSC_VER) && !defined(_WIN64)
#define EDK_DEFINE_AUTO_GETNEWINF_IMPL(LIB_STEM)                                                        \
    __pragma(comment(linker, "/EXPORT:GetNewInf=_GetNewInf@0"))                                         \
    extern "C" ::edk::abi::lib_info* EDK_WINAPI GetNewInf() {                                           \
        return &edk_auto_##LIB_STEM::ensure_ready().lib_info;                                           \
    }
#else
#define EDK_DEFINE_AUTO_GETNEWINF_IMPL(LIB_STEM)                                                        \
    extern "C" EDK_EXPORT ::edk::abi::lib_info* EDK_WINAPI GetNewInf() {                                \
        return &edk_auto_##LIB_STEM::ensure_ready().lib_info;                                           \
    }
#endif
#endif
