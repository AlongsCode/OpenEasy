#pragma once
#include "../../edk/include/edk.hpp"
#include "../../edk/include/edk/platform.hpp"
#include "../core/mvision.hpp"
#include <memory>

namespace mv_lib {

// 固定类型 ID（0 起连续编号，不可重排）
enum : std::int32_t {
    TYPE_MV_CN = 0, // 机器识图（中文方法 + 英文别名）
    TYPE_MV_EN = 1, // MachineVision（英文方法）
    TYPE_MODEL = 2, // 模型识图
};

struct MvHandle {
    std::shared_ptr<mv::MachineVision> impl;

    MvHandle() : impl(std::make_shared<mv::MachineVision>()) {}
    MvHandle(const MvHandle& other)
        : impl(other.impl ? other.impl : std::make_shared<mv::MachineVision>()) {}
    MvHandle& operator=(const MvHandle& other) {
        if (this != &other) {
            impl = other.impl ? other.impl : std::make_shared<mv::MachineVision>();
        }
        return *this;
    }

    mv::MachineVision& get() {
        if (!impl) impl = std::make_shared<mv::MachineVision>();
        return *impl;
    }
};

struct ModelHandle {
    std::shared_ptr<mv::ModelVision> impl;

    ModelHandle() : impl(std::make_shared<mv::ModelVision>()) {}
    ModelHandle(const ModelHandle& other)
        : impl(other.impl ? other.impl : std::make_shared<mv::ModelVision>()) {}
    ModelHandle& operator=(const ModelHandle& other) {
        if (this != &other) {
            impl = other.impl ? other.impl : std::make_shared<mv::ModelVision>();
        }
        return *this;
    }

    mv::ModelVision& get() {
        if (!impl) impl = std::make_shared<mv::ModelVision>();
        return *impl;
    }
};

} // namespace mv_lib

// 双类方法注册：slot 9+PAIR_ID*2 挂到机器识图，9+PAIR_ID*2+1 挂到 MachineVision
#ifdef __E_STATIC_LIB
#define MV_DUAL_METHOD_META(PAIR_ID, EN_SYM, CPP_FN, CN_NAME, EN_NAME, EXPLAIN, ...)
#define MV_AI_METHOD_META(SLOT_ID, EN_SYM, CPP_FN, CN_NAME, EN_NAME, EXPLAIN, ...)
#else
#define MV_DUAL_METHOD_META(PAIR_ID, EN_SYM, CPP_FN, CN_NAME, EN_NAME, EXPLAIN, ...)                    \
    namespace {                                                                                         \
        constexpr auto EDK_PP_CAT(mv_args_, EN_SYM) =                                                   \
            ::edk::make_arg_infos<&CPP_FN>(::edk::make_arg_desc_array(__VA_ARGS__));                    \
        constexpr ::edk::cmd_slot EDK_PP_CAT(mv_slot_cn_, EN_SYM) = {                                   \
            ::edk::make_cmd_info<&CPP_FN>(                                                              \
                CN_NAME, EN_NAME, EXPLAIN, static_cast<std::int16_t>(-1),                               \
                EDK_PP_CAT(mv_args_, EN_SYM).data(),                                                    \
                static_cast<std::int32_t>(::edk::detail::fn_traits<decltype(&CPP_FN)>::visible_arity),  \
                ::edk::abi::ct_none, ::edk::abi::level::simple, ::edk::abi::os_win),                    \
            &EDK_PP_CAT(mv_cn_, EN_SYM), EDK_PP_STR(EDK_PP_CAT(mv_cn_, EN_SYM))                         \
        };                                                                                              \
        constexpr ::edk::cmd_slot EDK_PP_CAT(mv_slot_en_, EN_SYM) = {                                   \
            ::edk::make_cmd_info<&CPP_FN>(                                                              \
                EN_NAME, EN_NAME, EXPLAIN, static_cast<std::int16_t>(-1),                               \
                EDK_PP_CAT(mv_args_, EN_SYM).data(),                                                    \
                static_cast<std::int32_t>(::edk::detail::fn_traits<decltype(&CPP_FN)>::visible_arity),  \
                ::edk::abi::ct_none, ::edk::abi::level::simple, ::edk::abi::os_win),                    \
            &EDK_PP_CAT(mv_en_, EN_SYM), EDK_PP_STR(EDK_PP_CAT(mv_en_, EN_SYM))                         \
        };                                                                                              \
    }                                                                                                   \
    static constexpr ::edk::modular::cmd_record EDK_PP_CAT(mv_crec_cn_, EN_SYM) = {                     \
        static_cast<std::int32_t>(9 + (PAIR_ID) * 2), ::mv_lib::TYPE_MV_CN,                             \
        EDK_PP_CAT(mv_slot_cn_, EN_SYM)                                                                 \
    };                                                                                                  \
    extern "C" EDK_SEC_CMD_ITEM const ::edk::modular::cmd_record* const                                 \
        EDK_PP_CAT(mv_cslot_cn_, EN_SYM) = &EDK_PP_CAT(mv_crec_cn_, EN_SYM);                            \
    EDK_KEEP_C_SYM(EDK_PP_CAT(mv_cslot_cn_, EN_SYM))                                                    \
    static constexpr ::edk::modular::cmd_record EDK_PP_CAT(mv_crec_en_, EN_SYM) = {                     \
        static_cast<std::int32_t>(9 + (PAIR_ID) * 2 + 1), ::mv_lib::TYPE_MV_EN,                         \
        EDK_PP_CAT(mv_slot_en_, EN_SYM)                                                                 \
    };                                                                                                  \
    extern "C" EDK_SEC_CMD_ITEM const ::edk::modular::cmd_record* const                                 \
        EDK_PP_CAT(mv_cslot_en_, EN_SYM) = &EDK_PP_CAT(mv_crec_en_, EN_SYM);                            \
    EDK_KEEP_C_SYM(EDK_PP_CAT(mv_cslot_en_, EN_SYM))

#define MV_AI_METHOD_META(SLOT_ID, EN_SYM, CPP_FN, CN_NAME, EN_NAME, EXPLAIN, ...)                      \
    namespace {                                                                                         \
        constexpr auto EDK_PP_CAT(mv_ai_args_, EN_SYM) =                                                \
            ::edk::make_arg_infos<&CPP_FN>(::edk::make_arg_desc_array(__VA_ARGS__));                    \
        constexpr ::edk::cmd_slot EDK_PP_CAT(mv_slot_ai_, EN_SYM) = {                                   \
            ::edk::make_cmd_info<&CPP_FN>(                                                              \
                CN_NAME, EN_NAME, EXPLAIN, static_cast<std::int16_t>(-1),                               \
                EDK_PP_CAT(mv_ai_args_, EN_SYM).data(),                                                 \
                static_cast<std::int32_t>(::edk::detail::fn_traits<decltype(&CPP_FN)>::visible_arity),  \
                ::edk::abi::ct_none, ::edk::abi::level::simple, ::edk::abi::os_win),                    \
            &EDK_PP_CAT(mv_ai_, EN_SYM), EDK_PP_STR(EDK_PP_CAT(mv_ai_, EN_SYM))                         \
        };                                                                                              \
    }                                                                                                   \
    static constexpr ::edk::modular::cmd_record EDK_PP_CAT(mv_crec_ai_, EN_SYM) = {                     \
        static_cast<std::int32_t>(SLOT_ID), ::mv_lib::TYPE_MODEL,                                       \
        EDK_PP_CAT(mv_slot_ai_, EN_SYM)                                                                 \
    };                                                                                                  \
    extern "C" EDK_SEC_CMD_ITEM const ::edk::modular::cmd_record* const                                 \
        EDK_PP_CAT(mv_cslot_ai_, EN_SYM) = &EDK_PP_CAT(mv_crec_ai_, EN_SYM);                            \
    EDK_KEEP_C_SYM(EDK_PP_CAT(mv_cslot_ai_, EN_SYM))
#endif

#define MV_DUAL_METHOD(PAIR_ID, EN_SYM, CPP_FN, CN_NAME, EN_NAME, EXPLAIN, ...)                         \
    EDK_DETAIL_CMD_ENTRY(EDK_PP_CAT(mv_cn_, EN_SYM), ::edk::detail::invoke_thunk<&CPP_FN>)              \
    EDK_DETAIL_CMD_ENTRY(EDK_PP_CAT(mv_en_, EN_SYM), ::edk::detail::invoke_thunk<&CPP_FN>)              \
    MV_DUAL_METHOD_META(PAIR_ID, EN_SYM, CPP_FN, CN_NAME, EN_NAME, EXPLAIN, __VA_ARGS__)

#define MV_AI_METHOD(SLOT_ID, EN_SYM, CPP_FN, CN_NAME, EN_NAME, EXPLAIN, ...)                           \
    EDK_DETAIL_CMD_ENTRY(EDK_PP_CAT(mv_ai_, EN_SYM), ::edk::detail::invoke_thunk<&CPP_FN>)              \
    MV_AI_METHOD_META(SLOT_ID, EN_SYM, CPP_FN, CN_NAME, EN_NAME, EXPLAIN, __VA_ARGS__)
