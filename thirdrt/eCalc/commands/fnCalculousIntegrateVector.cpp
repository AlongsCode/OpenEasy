#include "../library.hpp"
#include "../ecalc_analysis.hpp"

// 命令 29「离散化数值积分」

namespace {
void implement(
    abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) {
    ecalc::Array1DView vec{};
    if (argc < 5 || !args || !ecalc::get_double_ary_1d(args, argc, 1, vec)) {
        ecalc::set_double_result(result, 0.0);
        return;
    }

    const double h = ecalc::req_double_arg(args, argc, 2, 0.0);
    const std::int32_t low = ecalc::req_int_arg(args, argc, 3, 0);
    const std::int32_t high = ecalc::req_int_arg(args, argc, 4, -1);

    double area = 0.0;
    ecalc::integrate_vector(vec.span(), h, low, high, area);
    ecalc::set_double_result(result, area);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "浮点向量",
        .m_szExplain = "一维数组，它保存离散样本集",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::sdt_double,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::ReceiveArrayData,
    },
    {
        .m_szName = "样本区间",
        .m_szExplain = "定义采样数据集之间的样本区间",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::sdt_double,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "积分下限",
        .m_szExplain = "积分的下限，本参数为大于等于0且小于等于\"浮点向量\"参数数组下标数减1的整数，该参数必须小于参数\"积分上限\"，否则将出错",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "积分上限",
        .m_szExplain = "积分的上限，本参数为大于等于0且小于等于\"浮点向量\"参数数组下标数减1的整数，该参数必须大于参数\"积分下限\"",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "离散化数值积分",
    .m_szEgName = "IntegrateVector",
    .m_szExplain = "计算一个离散化的抽样数据集的数值积分(即通常曲线下的面积)。采用的算法是Simpson 1/3法则和Simpson 3/8法则，与其他方法不同，这个方法可以同时处理偶数次和奇数次观察的数据集",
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

EDK_DEFINE_NAMED_RAW_CMD(eCalc, 29, ecalc_fnCalculousIntegrateVector,
    implement, command)
