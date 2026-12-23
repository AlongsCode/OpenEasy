#include "../library.hpp"

// 命令 6「求复数指数」
// 所属类 edk_lib::ecalc::Complex

namespace {
void implement(
    abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) {
    const ecalc::Complex z = ecalc::read_complex_param(args, argc, 1);
    ecalc::return_boxed_object<ecalc::Complex>(result, z.exp());
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "复数数据",
        .m_szExplain = "该参数提供需要参与计算的复数数据",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::local_type(0),
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "求复数指数",
    .m_szEgName = "ComplexExp",
    .m_szExplain = "计算以e为底，以复数为幂的值",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux)),
    .m_dtRetValType = abi::local_type(0),
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_shtBitmapIndex = 0,
    .m_shtBitmapCount = 0,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(eCalc, 6, ecalc_fnComplexExp,
    implement, command)
