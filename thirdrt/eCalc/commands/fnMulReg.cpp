#include "../library.hpp"
#include "../ecalc_analysis.hpp"

// 命令 35「多重回归」

namespace {
void implement(
    abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) {
    if (argc < 11 || !args) {
        ecalc::set_bool_result(result, false);
        return;
    }

    ecalc::Array2DView x_mat{};
    ecalc::Array1DView y_vec{};
    ecalc::Array1DView b_vec{};
    ecalc::Array1DView yhat_vec{};
    ecalc::Array1DView resid_vec{};
    ecalc::Array1DView sb_vec{};

    if (!ecalc::get_double_ary_2d(args, argc, 1, x_mat)
        || !ecalc::get_double_ary_1d(args, argc, 2, y_vec)
        || !ecalc::get_double_ary_1d(args, argc, 3, b_vec)
        || !ecalc::get_double_ary_1d(args, argc, 4, yhat_vec)
        || !ecalc::get_double_ary_1d(args, argc, 5, resid_vec)
        || !ecalc::get_double_ary_1d(args, argc, 7, sb_vec)) {
        ecalc::set_bool_result(result, false);
        return;
    }

    // Accept both `X.cols + 1` (full intercept + slopes) and legacy `X.cols`
    // without overflowing `b_vec` or `sb_vec`.
    const bool b_ok = (b_vec.count == x_mat.cols + 1) || (b_vec.count == x_mat.cols);
    const bool sb_ok = (sb_vec.count == x_mat.cols + 1) || (sb_vec.count == x_mat.cols);
    if (y_vec.count != x_mat.rows
        || yhat_vec.count != x_mat.rows
        || resid_vec.count != x_mat.rows
        || !b_ok || !sb_ok) {
        ecalc::set_bool_result(result, false);
        return;
    }

    double se = 0.0;
    double r2 = 0.0;
    double r = 0.0;
    std::int32_t singular = 1;
    bool ok = false;
    try {
        ok = ecalc::multiple_regression_compute(
            x_mat.data,
            y_vec.data,
            x_mat.cols,
            x_mat.rows,
            b_vec.data,
            b_vec.count,
            yhat_vec.data,
            resid_vec.data,
            se,
            sb_vec.data,
            sb_vec.count,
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
        .m_szName = "原始数据",
        .m_szExplain = "该参数是二维数组，保存被分析的原始数据",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::sdt_double,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::ReceiveArrayData,
    },
    {
        .m_szName = "x矩阵行列式",
        .m_szExplain = "列数和第一个参数行数一样的一维数组",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::sdt_double,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::ReceiveArrayData,
    },
    {
        .m_szName = "回归方程系数",
        .m_szExplain = "该参数为列数和第一个参数一样的一维数组，它返回计算出来的回归方程系数",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::sdt_double,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::ReceiveArrayData,
    },
    {
        .m_szName = "y估值",
        .m_szExplain = "该参数为列数与第一个参数行数一样的二维数组，它返回用回归系数计算的y的估值",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::sdt_double,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::ReceiveArrayData,
    },
    {
        .m_szName = "残差值",
        .m_szExplain = "该参数为列数与第一个参数行数一样的二维数组，它返回残差值(y的估值与y的观察值之差)",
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
        .m_szExplain = "该参数是列数与第一个参数一样的一维数组，它返回系数估计的标准误差",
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
        .m_szName = "是否回归矩阵奇异",
        .m_szExplain = "如果回归矩阵奇异，则返回一个非\"0\"值，否则返回\"0\"",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::ReceiveVar,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "多重回归",
    .m_szEgName = "MulReg",
    .m_szExplain = "对数据集建立一个最小二乘线性多重回归方程。它返回回归方程的系数、y的估值、残差、估计的标准误差、回归系数的标准误差、确定系数和相关系数",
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

EDK_DEFINE_NAMED_RAW_CMD(eCalc, 35, ecalc_fnMulReg,
    implement, command)
