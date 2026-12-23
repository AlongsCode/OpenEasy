#include "../library.hpp"
#include "../ecalc_analysis.hpp"

// 命令 30「函数数值积分」

namespace {
void implement(
    abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) {
    if (argc < 4 || !args) {
        ecalc::set_double_result(result, 0.0);
        return;
    }

    const std::int32_t n = ecalc::req_int_arg(args, argc, 1, 0);
    const double low = ecalc::req_double_arg(args, argc, 2, 0.0);
    const double high = ecalc::req_double_arg(args, argc, 3, 0.0);

    double area = 0.0;
    ecalc::integrate_function(n, low, high, area);
    ecalc::set_double_result(result, area);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "样本区间",
        .m_szExplain = "数据集的样本区间，该参数必须为正整数，否则将出错",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "积分下限",
        .m_szExplain = "积分下限，该参数必须小于参数\"积分上限\"，否则将出错",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::sdt_double,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "积分上限",
        .m_szExplain = "积分上限，该参数必须大于参数\"积分下限\"，否则将出错",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::sdt_double,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "函数数值积分",
    .m_szEgName = "IntegrateFunction",
    .m_szExplain = "计算一个所指定的函数的数值积分(即通常曲线下的面积)。采用的算法是Simpson 1/3法则和Simpson 3/8 法则",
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

EDK_DEFINE_NAMED_RAW_CMD(eCalc, 30, ecalc_fnCalculousIntegrateFunction,
    implement, command)
