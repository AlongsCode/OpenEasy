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

EDK_DEFINE_NAMED_RAW_CMD(Figures, 1, edk_Figures_cmd_1, implement, command)
EDK_DEFINE_NAMED_RAW_CMD(Figures, 2, edk_Figures_cmd_2, implement, command)
EDK_DEFINE_NAMED_RAW_CMD(Figures, 3, edk_Figures_cmd_3, implement, command)
EDK_DEFINE_NAMED_RAW_CMD(Figures, 4, edk_Figures_cmd_4, implement, command)
EDK_DEFINE_NAMED_RAW_CMD(Figures, 5, edk_Figures_cmd_5, implement, command)
EDK_DEFINE_NAMED_RAW_CMD(Figures, 6, edk_Figures_cmd_6, implement, command)
EDK_DEFINE_NAMED_RAW_CMD(Figures, 7, edk_Figures_cmd_7, implement, command)
EDK_DEFINE_NAMED_RAW_CMD(Figures, 8, edk_Figures_cmd_8, implement, command)
EDK_DEFINE_NAMED_RAW_CMD(Figures, 9, edk_Figures_cmd_9, implement, command)
EDK_DEFINE_NAMED_RAW_CMD(Figures, 10, edk_Figures_cmd_10, implement, command)
EDK_DEFINE_NAMED_RAW_CMD(Figures, 11, edk_Figures_cmd_11, implement, command)
EDK_DEFINE_NAMED_RAW_CMD(Figures, 12, edk_Figures_cmd_12, implement, command)
EDK_DEFINE_NAMED_RAW_CMD(Figures, 13, edk_Figures_cmd_13, implement, command)
EDK_DEFINE_NAMED_RAW_CMD(Figures, 14, edk_Figures_cmd_14, implement, command)
EDK_DEFINE_NAMED_RAW_CMD(Figures, 15, edk_Figures_cmd_15, implement, command)
EDK_DEFINE_NAMED_RAW_CMD(Figures, 16, edk_Figures_cmd_16, implement, command)
EDK_DEFINE_NAMED_RAW_CMD(Figures, 17, edk_Figures_cmd_17, implement, command)
EDK_DEFINE_NAMED_RAW_CMD(Figures, 18, edk_Figures_cmd_18, implement, command)
EDK_DEFINE_NAMED_RAW_CMD(Figures, 19, edk_Figures_cmd_19, implement, command)
EDK_DEFINE_NAMED_RAW_CMD(Figures, 21, edk_Figures_cmd_21, implement, command)
EDK_DEFINE_NAMED_RAW_CMD(Figures, 23, edk_Figures_cmd_23, implement, command)
EDK_DEFINE_NAMED_RAW_CMD(Figures, 24, edk_Figures_cmd_24, implement, command)
EDK_DEFINE_NAMED_RAW_CMD(Figures, 31, edk_Figures_cmd_31, implement, command)
EDK_DEFINE_NAMED_RAW_CMD(Figures, 32, edk_Figures_cmd_32, implement, command)
EDK_DEFINE_NAMED_RAW_CMD(Figures, 33, edk_Figures_cmd_33, implement, command)
EDK_DEFINE_NAMED_RAW_CMD(Figures, 34, edk_Figures_cmd_34, implement, command)
EDK_DEFINE_NAMED_RAW_CMD(Figures, 35, edk_Figures_cmd_35, implement, command)
EDK_DEFINE_NAMED_RAW_CMD(Figures, 36, edk_Figures_cmd_36, implement, command)
EDK_DEFINE_NAMED_RAW_CMD(Figures, 37, edk_Figures_cmd_37, implement, command)
EDK_DEFINE_NAMED_RAW_CMD(Figures, 38, edk_Figures_cmd_38, implement, command)
EDK_DEFINE_NAMED_RAW_CMD(Figures, 42, edk_Figures_cmd_42, implement, command)
EDK_DEFINE_NAMED_RAW_CMD(Figures, 43, edk_Figures_cmd_43, implement, command)
EDK_DEFINE_NAMED_RAW_CMD(Figures, 44, edk_Figures_cmd_44, implement, command)
EDK_DEFINE_NAMED_RAW_CMD(Figures, 45, edk_Figures_cmd_45, implement, command)
EDK_DEFINE_NAMED_RAW_CMD(Figures, 46, edk_Figures_cmd_46, implement, command)
EDK_DEFINE_NAMED_RAW_CMD(Figures, 47, edk_Figures_cmd_47, implement, command)
EDK_DEFINE_NAMED_RAW_CMD(Figures, 48, edk_Figures_cmd_48, implement, command)
EDK_DEFINE_NAMED_RAW_CMD(Figures, 49, edk_Figures_cmd_49, implement, command)
EDK_DEFINE_NAMED_RAW_CMD(Figures, 50, edk_Figures_cmd_50, implement, command)
EDK_DEFINE_NAMED_RAW_CMD(Figures, 51, edk_Figures_cmd_51, implement, command)
EDK_DEFINE_NAMED_RAW_CMD(Figures, 52, edk_Figures_cmd_52, implement, command)
EDK_DEFINE_NAMED_RAW_CMD(Figures, 53, edk_Figures_cmd_53, implement, command)
EDK_DEFINE_NAMED_RAW_CMD(Figures, 54, edk_Figures_cmd_54, implement, command)
EDK_DEFINE_NAMED_RAW_CMD(Figures, 55, edk_Figures_cmd_55, implement, command)
EDK_DEFINE_NAMED_RAW_CMD(Figures, 56, edk_Figures_cmd_56, implement, command)
EDK_DEFINE_NAMED_RAW_CMD(Figures, 57, edk_Figures_cmd_57, implement, command)
EDK_DEFINE_NAMED_RAW_CMD(Figures, 58, edk_Figures_cmd_58, implement, command)
EDK_DEFINE_NAMED_RAW_CMD(Figures, 59, edk_Figures_cmd_59, implement, command)
EDK_DEFINE_NAMED_RAW_CMD(Figures, 63, edk_Figures_cmd_63, implement, command)
EDK_DEFINE_NAMED_RAW_CMD(Figures, 87, edk_Figures_cmd_87, implement, command)
EDK_DEFINE_NAMED_RAW_CMD(Figures, 88, edk_Figures_cmd_88, implement, command)
EDK_DEFINE_NAMED_RAW_CMD(Figures, 89, edk_Figures_cmd_89, implement, command)
EDK_DEFINE_NAMED_RAW_CMD(Figures, 90, edk_Figures_cmd_90, implement, command)
EDK_DEFINE_NAMED_RAW_CMD(Figures, 91, edk_Figures_cmd_91, implement, command)
EDK_DEFINE_NAMED_RAW_CMD(Figures, 92, edk_Figures_cmd_92, implement, command)
EDK_DEFINE_NAMED_RAW_CMD(Figures, 93, edk_Figures_cmd_93, implement, command)
EDK_DEFINE_NAMED_RAW_CMD(Figures, 94, edk_Figures_cmd_94, implement, command)
EDK_DEFINE_NAMED_RAW_CMD(Figures, 95, edk_Figures_cmd_95, implement, command)
EDK_DEFINE_NAMED_RAW_CMD(Figures, 100, edk_Figures_cmd_100, implement, command)
EDK_DEFINE_NAMED_RAW_CMD(Figures, 101, edk_Figures_cmd_101, implement, command)
EDK_DEFINE_NAMED_RAW_CMD(Figures, 118, edk_Figures_cmd_118, implement, command)
EDK_DEFINE_NAMED_RAW_CMD(Figures, 119, edk_Figures_cmd_119, implement, command)
