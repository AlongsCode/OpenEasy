#include "../library.hpp"

// 原库保留隐藏槽位。
namespace {
void implement(abi::mdata_inf* result, [[maybe_unused]] std::int32_t argc, [[maybe_unused]] abi::mdata_inf* args) {
    if (result) *result = {};
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "???",
    .m_szEgName = "???",
    .m_szExplain = nullptr,
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::Hidden,
    .m_dtRetValType = abi::sdt_null,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(iext5, 1, edk_iext5_cmd_1, implement, command)
EDK_DEFINE_NAMED_RAW_CMD(iext5, 2, edk_iext5_cmd_2, implement, command)
EDK_DEFINE_NAMED_RAW_CMD(iext5, 3, edk_iext5_cmd_3, implement, command)
EDK_DEFINE_NAMED_RAW_CMD(iext5, 4, edk_iext5_cmd_4, implement, command)
EDK_DEFINE_NAMED_RAW_CMD(iext5, 5, edk_iext5_cmd_5, implement, command)
EDK_DEFINE_NAMED_RAW_CMD(iext5, 6, edk_iext5_cmd_6, implement, command)
EDK_DEFINE_NAMED_RAW_CMD(iext5, 7, edk_iext5_cmd_7, implement, command)
EDK_DEFINE_NAMED_RAW_CMD(iext5, 8, edk_iext5_cmd_8, implement, command)
EDK_DEFINE_NAMED_RAW_CMD(iext5, 9, edk_iext5_cmd_9, implement, command)
EDK_DEFINE_NAMED_RAW_CMD(iext5, 10, edk_iext5_cmd_10, implement, command)
EDK_DEFINE_NAMED_RAW_CMD(iext5, 11, edk_iext5_cmd_11, implement, command)
EDK_DEFINE_NAMED_RAW_CMD(iext5, 12, edk_iext5_cmd_12, implement, command)
EDK_DEFINE_NAMED_RAW_CMD(iext5, 13, edk_iext5_cmd_13, implement, command)
EDK_DEFINE_NAMED_RAW_CMD(iext5, 14, edk_iext5_cmd_14, implement, command)
EDK_DEFINE_NAMED_RAW_CMD(iext5, 15, edk_iext5_cmd_15, implement, command)
EDK_DEFINE_NAMED_RAW_CMD(iext5, 16, edk_iext5_cmd_16, implement, command)
EDK_DEFINE_NAMED_RAW_CMD(iext5, 17, edk_iext5_cmd_17, implement, command)
EDK_DEFINE_NAMED_RAW_CMD(iext5, 18, edk_iext5_cmd_18, implement, command)
EDK_DEFINE_NAMED_RAW_CMD(iext5, 19, edk_iext5_cmd_19, implement, command)
EDK_DEFINE_NAMED_RAW_CMD(iext5, 22, edk_iext5_cmd_22, implement, command)
EDK_DEFINE_NAMED_RAW_CMD(iext5, 23, edk_iext5_cmd_23, implement, command)
EDK_DEFINE_NAMED_RAW_CMD(iext5, 25, edk_iext5_cmd_25, implement, command)
EDK_DEFINE_NAMED_RAW_CMD(iext5, 27, edk_iext5_cmd_27, implement, command)
EDK_DEFINE_NAMED_RAW_CMD(iext5, 28, edk_iext5_cmd_28, implement, command)
EDK_DEFINE_NAMED_RAW_CMD(iext5, 29, edk_iext5_cmd_29, implement, command)
EDK_DEFINE_NAMED_RAW_CMD(iext5, 30, edk_iext5_cmd_30, implement, command)
EDK_DEFINE_NAMED_RAW_CMD(iext5, 31, edk_iext5_cmd_31, implement, command)
EDK_DEFINE_NAMED_RAW_CMD(iext5, 32, edk_iext5_cmd_32, implement, command)
EDK_DEFINE_NAMED_RAW_CMD(iext5, 33, edk_iext5_cmd_33, implement, command)
EDK_DEFINE_NAMED_RAW_CMD(iext5, 34, edk_iext5_cmd_34, implement, command)
EDK_DEFINE_NAMED_RAW_CMD(iext5, 35, edk_iext5_cmd_35, implement, command)
EDK_DEFINE_NAMED_RAW_CMD(iext5, 36, edk_iext5_cmd_36, implement, command)
EDK_DEFINE_NAMED_RAW_CMD(iext5, 37, edk_iext5_cmd_37, implement, command)
EDK_DEFINE_NAMED_RAW_CMD(iext5, 38, edk_iext5_cmd_38, implement, command)
EDK_DEFINE_NAMED_RAW_CMD(iext5, 39, edk_iext5_cmd_39, implement, command)
EDK_DEFINE_NAMED_RAW_CMD(iext5, 40, edk_iext5_cmd_40, implement, command)
EDK_DEFINE_NAMED_RAW_CMD(iext5, 41, edk_iext5_cmd_41, implement, command)
EDK_DEFINE_NAMED_RAW_CMD(iext5, 42, edk_iext5_cmd_42, implement, command)
EDK_DEFINE_NAMED_RAW_CMD(iext5, 43, edk_iext5_cmd_43, implement, command)
EDK_DEFINE_NAMED_RAW_CMD(iext5, 44, edk_iext5_cmd_44, implement, command)
EDK_DEFINE_NAMED_RAW_CMD(iext5, 45, edk_iext5_cmd_45, implement, command)
EDK_DEFINE_NAMED_RAW_CMD(iext5, 46, edk_iext5_cmd_46, implement, command)
EDK_DEFINE_NAMED_RAW_CMD(iext5, 47, edk_iext5_cmd_47, implement, command)
EDK_DEFINE_NAMED_RAW_CMD(iext5, 48, edk_iext5_cmd_48, implement, command)
EDK_DEFINE_NAMED_RAW_CMD(iext5, 49, edk_iext5_cmd_49, implement, command)
EDK_DEFINE_NAMED_RAW_CMD(iext5, 50, edk_iext5_cmd_50, implement, command)
EDK_DEFINE_NAMED_RAW_CMD(iext5, 51, edk_iext5_cmd_51, implement, command)
EDK_DEFINE_NAMED_RAW_CMD(iext5, 52, edk_iext5_cmd_52, implement, command)
EDK_DEFINE_NAMED_RAW_CMD(iext5, 53, edk_iext5_cmd_53, implement, command)
EDK_DEFINE_NAMED_RAW_CMD(iext5, 54, edk_iext5_cmd_54, implement, command)
EDK_DEFINE_NAMED_RAW_CMD(iext5, 55, edk_iext5_cmd_55, implement, command)
EDK_DEFINE_NAMED_RAW_CMD(iext5, 56, edk_iext5_cmd_56, implement, command)
EDK_DEFINE_NAMED_RAW_CMD(iext5, 57, edk_iext5_cmd_57, implement, command)
EDK_DEFINE_NAMED_RAW_CMD(iext5, 58, edk_iext5_cmd_58, implement, command)
EDK_DEFINE_NAMED_RAW_CMD(iext5, 59, edk_iext5_cmd_59, implement, command)
