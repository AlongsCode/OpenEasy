#include "../library.hpp"
#include "../ecalc_analysis.hpp"

// 命令 37「三次多项式方程」

namespace {
void implement(
    abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) {
    if (argc < 4 || !args) {
        ecalc::set_bool_result(result, false);
        return;
    }

    ecalc::Array1DView xv{};
    ecalc::Array1DView yv{};
    ecalc::Array2DView coeff{};

    if (!ecalc::get_double_ary_1d(args, argc, 1, xv)
        || !ecalc::get_double_ary_1d(args, argc, 2, yv)
        || !ecalc::get_double_ary_2d(args, argc, 3, coeff)) {
        ecalc::set_bool_result(result, false);
        return;
    }

    if (yv.count != xv.count || coeff.rows != xv.count || coeff.cols != 4) {
        ecalc::set_bool_result(result, false);
        return;
    }

    bool ok = false;
    try {
        ok = ecalc::cubic_splines_compute(xv.data, yv.data, xv.count, coeff.data);
    } catch (...) {
        ok = false;
    }

    ecalc::set_bool_result(result, ok);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "x值",
        .m_szExplain = "该参数是一个一维数组，它保存离散数据的x值",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::sdt_double,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::ReceiveArrayData,
    },
    {
        .m_szName = "y值",
        .m_szExplain = "该参数是列数和第一个参数一样的一维数组，它保存离散数据集的y值",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::sdt_double,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::ReceiveArrayData,
    },
    {
        .m_szName = "三次样条方程系数",
        .m_szExplain = "该参数是行数和第一个参数列数一样，列数为4的二维数组，它返回每个子区间上三次样条方程的系数",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::sdt_double,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::ReceiveArrayData,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "三次多项式方程",
    .m_szEgName = "CubicSplines",
    .m_szExplain = "本函数对离散数据集拟合一系列三次多项式方程。通过把原始数据点区间上的三次方程应用于插值中要使用的x值，在那个区间上的y值可能被插值。在每个子区间上(sv[i],sv[i+1])，三次样条形如：y的估值 = a[i] + b[i] * (x - xv[i]) + c[i] * (x - sv[i]) ^ 2 + d[i] * (s - sv[i]) ^ 3",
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

EDK_DEFINE_NAMED_RAW_CMD(eCalc, 37, ecalc_fnCubicSplines,
    implement, command)
