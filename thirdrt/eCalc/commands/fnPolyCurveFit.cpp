#include "../library.hpp"
#include "../ecalc_analysis.hpp"

// 命令 36「二乘曲线拟合」

namespace {
void implement(
    abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) {
    if (argc < 11 || !args) {
        ecalc::set_bool_result(result, false);
        return;
    }

    ecalc::Array1DView xv{};
    ecalc::Array1DView yv{};
    ecalc::Array1DView coeff{};
    ecalc::Array1DView yhat{};
    ecalc::Array1DView resid{};
    ecalc::Array1DView sb{};

    if (!ecalc::get_double_ary_1d(args, argc, 1, xv)
        || !ecalc::get_double_ary_1d(args, argc, 2, yv)
        || !ecalc::get_double_ary_1d(args, argc, 3, coeff)
        || !ecalc::get_double_ary_1d(args, argc, 4, yhat)
        || !ecalc::get_double_ary_1d(args, argc, 5, resid)
        || !ecalc::get_double_ary_1d(args, argc, 7, sb)) {
        ecalc::set_bool_result(result, false);
        return;
    }

    if (yv.count != xv.count
        || coeff.count != sb.count
        || yhat.count != xv.count
        || resid.count != xv.count) {
        ecalc::set_bool_result(result, false);
        return;
    }

    double se = 0.0;
    double r2 = 0.0;
    double r = 0.0;
    std::int32_t singular = 1;
    bool ok = false;
    try {
        ok = ecalc::poly_curve_fit_compute(
            xv.data,
            yv.data,
            xv.count,
            coeff.count,
            coeff.data,
            yhat.data,
            resid.data,
            se,
            sb.data,
            r2,
            r,
            singular);
    } catch (...) {
        ok = false;
    }

    if (!ok) {
        ecalc::set_bool_result(result, false);
        return;
    }

    ecalc::write_out_double(args, argc, 6, se);
    ecalc::write_out_double(args, argc, 8, r2);
    ecalc::write_out_double(args, argc, 9, r);
    ecalc::write_out_int(args, argc, 10, singular);
    ecalc::set_bool_result(result, true);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "独立变量观察值",
        .m_szExplain = "该参数是一个一维数组，保存独立变量的观察值",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::sdt_double,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::ReceiveArrayData,
    },
    {
        .m_szName = "相关变量观察值",
        .m_szExplain = "该参数为列数和第一个参数一样的一维数组，它保存相关变量的观察值",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::sdt_double,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::ReceiveArrayData,
    },
    {
        .m_szName = "多项式系数",
        .m_szExplain = "该参数是列数小于第一个参数的一维数组，它保存拟合多项式的系数，数组第1个成员保存常数，数组第2个成员保存x ^ 1的系数，数组第3个成员保存x ^ 2的系数，依此类推",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::sdt_double,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::ReceiveArrayData,
    },
    {
        .m_szName = "y估值",
        .m_szExplain = "该参数为列数和第一个参数一样的一维数组，它返回用多项式系数计算的y的估值",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::sdt_double,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::ReceiveArrayData,
    },
    {
        .m_szName = "残差值",
        .m_szExplain = "返回残差值。",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::sdt_double,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::ReceiveArrayData,
    },
    {
        .m_szName = "标准误差",
        .m_szExplain = "返回估计的标准误差",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::sdt_double,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::ReceiveVar,
    },
    {
        .m_szName = "估计标准误差",
        .m_szExplain = "该参数为列数和\"多项式系数\"一样的一维数组，它返回系数估计的标准误差",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::sdt_double,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::ReceiveArrayData,
    },
    {
        .m_szName = "r平方值",
        .m_szExplain = "返回r平方值 - 样本确定系数",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::sdt_double,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::ReceiveVar,
    },
    {
        .m_szName = "r值",
        .m_szExplain = "返回r值 - 样本相关系数",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::sdt_double,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::ReceiveVar,
    },
    {
        .m_szName = "是否奇异",
        .m_szExplain = "如果曲线拟合矩阵奇异则返回1",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::ReceiveVar,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "二乘曲线拟合",
    .m_szEgName = "PolyCurveFit",
    .m_szExplain = "本函数是一个广义最小二乘曲线拟合函数，它对一个相关或不相关变量数据集用线性系数拟合一个多项式",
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

EDK_DEFINE_NAMED_RAW_CMD(eCalc, 36, ecalc_fnPolyCurveFit,
    implement, command)
