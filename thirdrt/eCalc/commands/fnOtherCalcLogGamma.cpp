#include "../library.hpp"
#include "../ecalc_special.hpp"

// 命令 45「求伽玛对数」

namespace {
void implement(
    abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) {
    const double x = ecalc::special_req_double_arg(args, argc, 1);
    ecalc::set_double_result(result, ecalc::calc_log_gamma(x));
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "欲求Gamma的值",
        .m_szExplain = "欲求Gamma的值",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::sdt_double,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "求伽玛对数",
    .m_szEgName = "LogGamma",
    .m_szExplain = "求指定数的伽玛函数的对数",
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

EDK_DEFINE_NAMED_RAW_CMD(eCalc, 45, ecalc_fnOtherCalcLogGamma,
    implement, command)
