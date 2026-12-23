#include "../library.hpp"

// 命令 4「复数相乘」
// 所属类 edk_lib::ecalc::Complex

namespace {
void implement(
    abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) {
    const ecalc::Complex a = ecalc::read_complex_param(args, argc, 1);
    const ecalc::Complex b = ecalc::read_complex_param(args, argc, 2);
    ecalc::return_boxed_object<ecalc::Complex>(result, a * b);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "复数数据1",
        .m_szExplain = "该参数提供参与计算的复数数据1，例如：复数1 + 复数2，本参数提供复数1",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::local_type(0),
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "复数数据2",
        .m_szExplain = "该参数提供参与计算的复数数据2，例如：复数1 + 复数2算式，本参数提供复数2",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::local_type(0),
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "复数相乘",
    .m_szEgName = "ComplexMul",
    .m_szExplain = "求两个复数乘积",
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

EDK_DEFINE_NAMED_RAW_CMD(eCalc, 4, ecalc_fnComplexMul,
    implement, command)
