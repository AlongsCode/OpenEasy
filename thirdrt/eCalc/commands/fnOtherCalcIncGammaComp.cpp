#include "../library.hpp"
#include "../ecalc_special.hpp"

// 命令 47「求不完全伽玛2」

namespace {
void implement(
    abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) {
    const double a = ecalc::special_req_double_arg(args, argc, 1);
    const double x = ecalc::special_req_double_arg(args, argc, 2);
    ecalc::set_double_result(result, ecalc::calc_inc_gamma_comp(a, x));
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "a",
        .m_szExplain = "欲求Gamma值的a",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::sdt_double,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "x",
        .m_szExplain = "欲求Gamma值的x",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::sdt_double,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "求不完全伽玛2",
    .m_szEgName = "IncGammaComp",
    .m_szExplain = "本函数是定义在所有大于0的实数上的",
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

EDK_DEFINE_NAMED_RAW_CMD(eCalc, 47, ecalc_fnOtherCalcIncGammaComp,
    implement, command)
