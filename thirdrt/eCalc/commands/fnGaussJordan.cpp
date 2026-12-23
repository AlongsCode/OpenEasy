#include "../library.hpp"
#include "../ecalc_linalg.hpp"

// 命令 33「线性方程组」

namespace {
void implement(
    abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) {
    ecalc::Array2DView a{};
    ecalc::Array1DView y{};
    ecalc::Array1DView x{};
    ecalc::Array2DView ainv{};
    if (argc < 6 || !args ||
        !ecalc::get_double_ary_2d(args, argc, 1, a) ||
        !ecalc::get_double_ary_1d(args, argc, 2, y) ||
        !ecalc::get_double_ary_1d(args, argc, 3, x) ||
        !ecalc::get_double_ary_2d(args, argc, 4, ainv) ||
        a.rows != a.cols ||
        y.count != a.rows ||
        x.count != a.rows ||
        ainv.rows != a.rows || ainv.cols != a.cols ||
        !args[5].m_pDouble) {
        ecalc::set_bool_result(result, false);
        return;
    }

    try {
        double det = 0.0;
        const bool ok = ecalc::gauss_jordan_real(
            a.data, y.data, a.rows, x.data, ainv.data, det);
        *args[5].m_pDouble = det;
        ecalc::set_bool_result(result, ok);
    } catch (...) {
        *args[5].m_pDouble = 0.0;
        ecalc::set_bool_result(result, false);
    }
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "x变量系数",
        .m_szExplain = "该参数是一个二维正方形数组，数组宽度和高度相等，宽度和高度必须小于等于50，它保存x变量系数的方阵，该参数数组的数据必须提供全部不为0的数值，否则本方法将失败",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::sdt_double,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::ReceiveArrayData,
    },
    {
        .m_szName = "y向量",
        .m_szExplain = "该参数是列数和前一个参数一样的一维数组",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::sdt_double,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::ReceiveArrayData,
    },
    {
        .m_szName = "x变量解",
        .m_szExplain = "列数和第一个参数一样的一维数组",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::sdt_double,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::ReceiveArrayData,
    },
    {
        .m_szName = "x变量系数逆阵",
        .m_szExplain = "和第一个参数行列数一样的二维数组，它保存x变量系数矩阵的逆阵",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::sdt_double,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::ReceiveArrayData,
    },
    {
        .m_szName = "x矩阵行列式",
        .m_szExplain = "返回x变量系数矩阵的行列式",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::sdt_double,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::ReceiveVar,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "线性方程组",
    .m_szEgName = "GaussJordan",
    .m_szExplain = "本函数采用Gauss - Jordan方法求解实型线性方程组",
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

EDK_DEFINE_NAMED_RAW_CMD(eCalc, 33, ecalc_fnGaussJordan,
    implement, command)
