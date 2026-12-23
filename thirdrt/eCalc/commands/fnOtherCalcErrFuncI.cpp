#include "../library.hpp"
#include "../ecalc_special.hpp"

// 命令 56「求误差虚部」

namespace {
void implement(
    abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) {
    const double x = ecalc::special_req_double_arg(args, argc, 1);
    const double y = ecalc::special_req_double_arg(args, argc, 2);
    ecalc::set_double_result(result, ecalc::calc_err_func_i(x, y));
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "x",
        .m_szExplain = "保存复数的实部",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::sdt_double,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "y",
        .m_szExplain = "保存复数的虚部",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::sdt_double,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "求误差虚部",
    .m_szEgName = "ErrFuncI",
    .m_szExplain = "计算误差函数Z = x + iy的虚部",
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

EDK_DEFINE_NAMED_RAW_CMD(eCalc, 56, ecalc_fnOtherCalcErrFuncI,
    implement, command)
