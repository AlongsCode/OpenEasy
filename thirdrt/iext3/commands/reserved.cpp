#include "../units/arguments.hpp"

// 原库保留隐藏槽位。
namespace {
void implement(abi::mdata_inf *r, int argc, abi::mdata_inf *args) {
    if (r) r->m_int64 = 0;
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

EDK_DEFINE_NAMED_RAW_CMD(iext3, 34, edk_iext3_cmd_34, iext3::run_command<&implement>, command)
EDK_DEFINE_NAMED_RAW_CMD(iext3, 35, edk_iext3_cmd_35, iext3::run_command<&implement>, command)
EDK_DEFINE_NAMED_RAW_CMD(iext3, 36, edk_iext3_cmd_36, iext3::run_command<&implement>, command)
EDK_DEFINE_NAMED_RAW_CMD(iext3, 37, edk_iext3_cmd_37, iext3::run_command<&implement>, command)
EDK_DEFINE_NAMED_RAW_CMD(iext3, 38, edk_iext3_cmd_38, iext3::run_command<&implement>, command)
EDK_DEFINE_NAMED_RAW_CMD(iext3, 52, edk_iext3_cmd_52, iext3::run_command<&implement>, command)
EDK_DEFINE_NAMED_RAW_CMD(iext3, 53, edk_iext3_cmd_53, iext3::run_command<&implement>, command)
EDK_DEFINE_NAMED_RAW_CMD(iext3, 54, edk_iext3_cmd_54, iext3::run_command<&implement>, command)
EDK_DEFINE_NAMED_RAW_CMD(iext3, 55, edk_iext3_cmd_55, iext3::run_command<&implement>, command)
EDK_DEFINE_NAMED_RAW_CMD(iext3, 56, edk_iext3_cmd_56, iext3::run_command<&implement>, command)
EDK_DEFINE_NAMED_RAW_CMD(iext3, 57, edk_iext3_cmd_57, iext3::run_command<&implement>, command)
EDK_DEFINE_NAMED_RAW_CMD(iext3, 58, edk_iext3_cmd_58, iext3::run_command<&implement>, command)
EDK_DEFINE_NAMED_RAW_CMD(iext3, 59, edk_iext3_cmd_59, iext3::run_command<&implement>, command)
EDK_DEFINE_NAMED_RAW_CMD(iext3, 62, edk_iext3_cmd_62, iext3::run_command<&implement>, command)
EDK_DEFINE_NAMED_RAW_CMD(iext3, 63, edk_iext3_cmd_63, iext3::run_command<&implement>, command)
EDK_DEFINE_NAMED_RAW_CMD(iext3, 64, edk_iext3_cmd_64, iext3::run_command<&implement>, command)
EDK_DEFINE_NAMED_RAW_CMD(iext3, 65, edk_iext3_cmd_65, iext3::run_command<&implement>, command)
EDK_DEFINE_NAMED_RAW_CMD(iext3, 66, edk_iext3_cmd_66, iext3::run_command<&implement>, command)
EDK_DEFINE_NAMED_RAW_CMD(iext3, 72, edk_iext3_cmd_72, iext3::run_command<&implement>, command)
EDK_DEFINE_NAMED_RAW_CMD(iext3, 73, edk_iext3_cmd_73, iext3::run_command<&implement>, command)
EDK_DEFINE_NAMED_RAW_CMD(iext3, 74, edk_iext3_cmd_74, iext3::run_command<&implement>, command)
EDK_DEFINE_NAMED_RAW_CMD(iext3, 75, edk_iext3_cmd_75, iext3::run_command<&implement>, command)
EDK_DEFINE_NAMED_RAW_CMD(iext3, 76, edk_iext3_cmd_76, iext3::run_command<&implement>, command)
EDK_DEFINE_NAMED_RAW_CMD(iext3, 77, edk_iext3_cmd_77, iext3::run_command<&implement>, command)
EDK_DEFINE_NAMED_RAW_CMD(iext3, 78, edk_iext3_cmd_78, iext3::run_command<&implement>, command)
EDK_DEFINE_NAMED_RAW_CMD(iext3, 79, edk_iext3_cmd_79, iext3::run_command<&implement>, command)
EDK_DEFINE_NAMED_RAW_CMD(iext3, 80, edk_iext3_cmd_80, iext3::run_command<&implement>, command)
EDK_DEFINE_NAMED_RAW_CMD(iext3, 81, edk_iext3_cmd_81, iext3::run_command<&implement>, command)
EDK_DEFINE_NAMED_RAW_CMD(iext3, 82, edk_iext3_cmd_82, iext3::run_command<&implement>, command)
EDK_DEFINE_NAMED_RAW_CMD(iext3, 83, edk_iext3_cmd_83, iext3::run_command<&implement>, command)
EDK_DEFINE_NAMED_RAW_CMD(iext3, 84, edk_iext3_cmd_84, iext3::run_command<&implement>, command)
EDK_DEFINE_NAMED_RAW_CMD(iext3, 85, edk_iext3_cmd_85, iext3::run_command<&implement>, command)
EDK_DEFINE_NAMED_RAW_CMD(iext3, 86, edk_iext3_cmd_86, iext3::run_command<&implement>, command)
EDK_DEFINE_NAMED_RAW_CMD(iext3, 87, edk_iext3_cmd_87, iext3::run_command<&implement>, command)
EDK_DEFINE_NAMED_RAW_CMD(iext3, 88, edk_iext3_cmd_88, iext3::run_command<&implement>, command)
EDK_DEFINE_NAMED_RAW_CMD(iext3, 89, edk_iext3_cmd_89, iext3::run_command<&implement>, command)
EDK_DEFINE_NAMED_RAW_CMD(iext3, 90, edk_iext3_cmd_90, iext3::run_command<&implement>, command)
EDK_DEFINE_NAMED_RAW_CMD(iext3, 95, edk_iext3_cmd_95, iext3::run_command<&implement>, command)
EDK_DEFINE_NAMED_RAW_CMD(iext3, 96, edk_iext3_cmd_96, iext3::run_command<&implement>, command)
EDK_DEFINE_NAMED_RAW_CMD(iext3, 97, edk_iext3_cmd_97, iext3::run_command<&implement>, command)
EDK_DEFINE_NAMED_RAW_CMD(iext3, 98, edk_iext3_cmd_98, iext3::run_command<&implement>, command)
EDK_DEFINE_NAMED_RAW_CMD(iext3, 99, edk_iext3_cmd_99, iext3::run_command<&implement>, command)
EDK_DEFINE_NAMED_RAW_CMD(iext3, 100, edk_iext3_cmd_100, iext3::run_command<&implement>, command)
EDK_DEFINE_NAMED_RAW_CMD(iext3, 101, edk_iext3_cmd_101, iext3::run_command<&implement>, command)
EDK_DEFINE_NAMED_RAW_CMD(iext3, 102, edk_iext3_cmd_102, iext3::run_command<&implement>, command)
EDK_DEFINE_NAMED_RAW_CMD(iext3, 103, edk_iext3_cmd_103, iext3::run_command<&implement>, command)
EDK_DEFINE_NAMED_RAW_CMD(iext3, 104, edk_iext3_cmd_104, iext3::run_command<&implement>, command)
EDK_DEFINE_NAMED_RAW_CMD(iext3, 105, edk_iext3_cmd_105, iext3::run_command<&implement>, command)
EDK_DEFINE_NAMED_RAW_CMD(iext3, 106, edk_iext3_cmd_106, iext3::run_command<&implement>, command)
EDK_DEFINE_NAMED_RAW_CMD(iext3, 107, edk_iext3_cmd_107, iext3::run_command<&implement>, command)
EDK_DEFINE_NAMED_RAW_CMD(iext3, 108, edk_iext3_cmd_108, iext3::run_command<&implement>, command)
EDK_DEFINE_NAMED_RAW_CMD(iext3, 109, edk_iext3_cmd_109, iext3::run_command<&implement>, command)
EDK_DEFINE_NAMED_RAW_CMD(iext3, 110, edk_iext3_cmd_110, iext3::run_command<&implement>, command)
