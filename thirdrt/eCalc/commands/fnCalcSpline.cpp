#include "../library.hpp"
#include "../ecalc_analysis.hpp"

// 命令 38「三次样条插值」

namespace {
void implement(
    abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) {
    if (argc < 5 || !args) {
        ecalc::set_bool_result(result, false);
        return;
    }

    ecalc::Array1DView xv{};
    ecalc::Array2DView coeff{};

    if (!ecalc::get_double_ary_1d(args, argc, 1, xv)
        || !ecalc::get_double_ary_2d(args, argc, 2, coeff)) {
        ecalc::set_bool_result(result, false);
        return;
    }

    if (coeff.rows != xv.count || coeff.cols != 4) {
        ecalc::set_bool_result(result, false);
        return;
    }

    const double xq = ecalc::req_double_arg(args, argc, 3, 0.0);
    double yq = 0.0;
    if (!ecalc::calc_spline_eval(xv.data, coeff.data, xv.count, xq, yq)) {
        ecalc::set_bool_result(result, false);
        return;
    }

    ecalc::write_out_double(args, argc, 4, yq);
    ecalc::set_bool_result(result, true);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "x值",
        .m_szExplain = "该参数为一维数组，它保存离散数据集的x值。用来确定在计算过程中使用哪个样条区间",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::sdt_double,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::ReceiveArrayData,
    },
    {
        .m_szName = "三次样条方程系数",
        .m_szExplain = "该参数是行数和第一个参数一样，列数为4的二维数组。它保存每个子区间的三次样条方程的系数",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::sdt_double,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::ReceiveArrayData,
    },
    {
        .m_szName = "插值x",
        .m_szExplain = "包含在插值中使用的x值",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::sdt_double,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "y值",
        .m_szExplain = "被计算的y值",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::sdt_double,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::ReceiveVar,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "三次样条插值",
    .m_szEgName = "CalcSpline",
    .m_szExplain = "该函数计算给定一个x值和由\"三次多项式方程\"计算的三次样条系数矩阵，y值的三次样条插值",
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

EDK_DEFINE_NAMED_RAW_CMD(eCalc, 38, ecalc_fnCalcSpline,
    implement, command)
