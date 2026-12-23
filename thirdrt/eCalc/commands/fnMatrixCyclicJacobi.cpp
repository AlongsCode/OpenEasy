#include "../library.hpp"
#include "../ecalc_linalg.hpp"

// 命令 21「求矩阵特征」

namespace {
void implement(
    abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) {
    if (result) {
        *result = {};
    }
    ecalc::Array2DView a{};
    ecalc::Array1DView eigvals{};
    ecalc::Array2DView eigvecs{};
    if (argc < 6 || !args ||
        !ecalc::get_double_ary_2d(args, argc, 1, a) ||
        !ecalc::get_double_ary_1d(args, argc, 2, eigvals) ||
        !ecalc::get_double_ary_2d(args, argc, 3, eigvecs) ||
        a.rows != a.cols ||
        eigvals.count != a.rows ||
        eigvecs.rows != a.rows || eigvecs.cols != a.cols ||
        !args[4].m_pInt || !args[5].m_pBool) {
        return;
    }

    std::int32_t iter_count = *args[4].m_pInt;
    bool converged = false;
    ecalc::cyclic_jacobi(a.data, a.rows, eigvals.data, eigvecs.data, iter_count, converged);
    *args[4].m_pInt = iter_count;
    *args[5].m_pBool = converged ? 1 : 0;
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "实数矩阵",
        .m_szExplain = "该参数为一个正方形实数矩阵",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::sdt_double,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::ReceiveArrayData,
    },
    {
        .m_szName = "向量",
        .m_szExplain = "该参数是一维数组，列数和第一个参数一样，返回第一个参数矩阵的特征值向量",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::sdt_double,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::ReceiveArrayData,
    },
    {
        .m_szName = "返回实数矩阵",
        .m_szExplain = "该参数数组是维数和行列数和第一个参数一样的矩阵，它的列是原始矩阵的eigenvectors",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::sdt_double,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::ReceiveArrayData,
    },
    {
        .m_szName = "记数",
        .m_szExplain = "包含完成迭代的最大迭代次数，它返回完成迭代的实际迭代次数",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::ReceiveVar,
    },
    {
        .m_szName = "收敛标志",
        .m_szExplain = "通过该参数判断是否收敛成功",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::sdt_bool,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::ReceiveVar,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "求矩阵特征",
    .m_szEgName = "CyclicJacobi",
    .m_szExplain = "用循环Jacobi算法计算一个实对称矩阵的特征值",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux)),
    .m_dtRetValType = abi::sdt_null,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_shtBitmapIndex = 0,
    .m_shtBitmapCount = 0,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(eCalc, 21, ecalc_fnMatrixCyclicJacobi,
    implement, command)
