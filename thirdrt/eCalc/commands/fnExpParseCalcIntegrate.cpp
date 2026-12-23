#include "../library.hpp"
#include "../ecalc_analysis.hpp"

// 命令 109「求积分表达式」

namespace {
void implement(
    abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) {
    if (argc < 6 || !args) {
        ecalc::set_bool_result(result, false);
        return;
    }

    const std::string_view expr = ecalc::req_text_arg(args, argc, 1);
    const double upper = ecalc::req_double_arg(args, argc, 2, 0.0);
    const double lower = ecalc::req_double_arg(args, argc, 3, 0.0);
    const double eps = ecalc::req_double_arg(args, argc, 4, 1.0e-4);

    double value = 0.0;
    bool ok = false;
    try {
        ok = ecalc::integrate_expression(expr, upper, lower, eps, value);
    } catch (...) {
        ok = false;
        value = 0.0;
    }

    ecalc::write_out_double(args, argc, 5, ok ? value : 0.0);
    ecalc::set_bool_result(result, ok);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "计算表达式",
        .m_szExplain = "该参数提供表示式文本，支持各种复杂的积分表达式，可含任何数学函数，如  3*exp(x)*tan(x)/(8+log(x))",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::sdt_text,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "积分上限",
        .m_szExplain = "积分的上限",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::sdt_double,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "积分下限",
        .m_szExplain = "积分的下限",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::sdt_double,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "误差",
        .m_szExplain = "允许的误差",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::sdt_double,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "计算结果",
        .m_szExplain = "计算的结果",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::sdt_double,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::ReceiveVar,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "求积分表达式",
    .m_szEgName = "CalcIntegrateExpression",
    .m_szExplain = "本方法可求各种复杂的积分表达式，可含任何数学函数，如  3*exp(x)*tan(x)/(8+log(x))，并且可以检查出表达式的错误，如果积分表达式有误或计算失败，本方法将返回假，计算成功本方法返回真",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux)),
    .m_dtRetValType = abi::sdt_bool,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_shtBitmapIndex = 0,
    .m_shtBitmapCount = 0,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(eCalc, 109, ecalc_fnExpParseCalcIntegrate,
    implement, command)
