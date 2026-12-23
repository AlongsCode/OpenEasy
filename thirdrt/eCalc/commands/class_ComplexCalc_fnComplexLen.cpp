#include "../library.hpp"

// 命令 7「求复数长度」
// 所属类 edk_lib::ecalc::Complex

namespace {
void implement(
    abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) {
    const ecalc::Complex z = ecalc::read_complex_param(args, argc, 1);
    ecalc::set_double_result(result, z.magnitude());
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
    .m_szName = "求复数长度",
    .m_szEgName = "ComplexMag",
    .m_szExplain = "计算一个复数的长度",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux)),
    .m_dtRetValType = abi::sdt_double,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_shtBitmapIndex = 0,
    .m_shtBitmapCount = 0,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(eCalc, 7, ecalc_fnComplexLen,
    implement, command)
