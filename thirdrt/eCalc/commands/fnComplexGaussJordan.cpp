#include "../library.hpp"
#include "../ecalc_linalg.hpp"

// 命令 34「复数线性方程组」（隐藏）

namespace {
void implement(
    abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) {
    if (argc < 6 || !args || !args[5].m_pDouble) {
        ecalc::set_bool_result(result, false);
        return;
    }

    try {
        std::int32_t a_rows = 0, a_cols = 0;
        std::vector<ecalc::Complex> a;
        std::vector<ecalc::Complex> y;
        if (!ecalc::read_complex_ary_2d(args, argc, 1, a_rows, a_cols, a) ||
            !ecalc::read_complex_ary_1d(args, argc, 2, y) ||
            a_rows != a_cols ||
            static_cast<std::int32_t>(y.size()) != a_rows) {
            *args[5].m_pDouble = 0.0;
            ecalc::set_bool_result(result, false);
            return;
        }

        const std::int32_t n = a_rows;
        if (n < 1 || n > (std::numeric_limits<std::int32_t>::max)() / 2) {
            *args[5].m_pDouble = 0.0;
            ecalc::set_bool_result(result, false);
            return;
        }

        // Validate output inverse array (2D Complex, n x n)
        std::int32_t inv_rows = 0, inv_cols = 0;
        void* inv_raw = nullptr;
        if (!ecalc::get_raw_ary_2d(args, argc, 4, inv_rows, inv_cols, inv_raw) ||
            inv_rows != n || inv_cols != n) {
            *args[5].m_pDouble = 0.0;
            ecalc::set_bool_result(result, false);
            return;
        }

        // Original metadata declares arg[2] (`args[3]`) as `sdt_double`, while
        // the documentation describes a 1D complex solution vector. Dispatch
        // cleanly at runtime on `args[3].m_dtDataType`:
        //   - `sdt_double`: accepts count == 2*n (interleaved Re/Im) or count == n (Re)
        //   - `local_type(0)` / untyped compound: accepts 1D Complex array of count == n
        const abi::data_type_t x_elem_dt = args[3].m_dtDataType & ~abi::dt_is_ary;
        const bool x_is_double = (x_elem_dt == abi::sdt_double);
        ecalc::Array1DView x_dbl{};
        std::int32_t x_cnt = 0;
        void* x_raw = nullptr;
        if (x_is_double) {
            if (!ecalc::get_double_ary_1d(args, argc, 3, x_dbl) ||
                (x_dbl.count != n && x_dbl.count != 2 * n)) {
                *args[5].m_pDouble = 0.0;
                ecalc::set_bool_result(result, false);
                return;
            }
        } else {
            if (!ecalc::get_raw_ary_1d(args, argc, 3, x_cnt, x_raw) || x_cnt != n) {
                *args[5].m_pDouble = 0.0;
                ecalc::set_bool_result(result, false);
                return;
            }
        }

        std::vector<ecalc::Complex> x_sol(static_cast<std::size_t>(n));
        std::vector<ecalc::Complex> inv_sol(a.size());
        double det = 0.0;
        if (!ecalc::gauss_jordan_complex(
                a.data(), y.data(), n, x_sol.data(), inv_sol.data(), det)) {
            *args[5].m_pDouble = 0.0;
            ecalc::set_bool_result(result, false);
            return;
        }

        if (!ecalc::write_complex_ary_2d_inplace(args, argc, 4, n, n, inv_sol)) {
            *args[5].m_pDouble = 0.0;
            ecalc::set_bool_result(result, false);
            return;
        }

        if (x_is_double) {
            const auto dim = static_cast<std::size_t>(n);
            if (x_dbl.count == 2 * n) {
                for (std::size_t i = 0; i < dim; ++i) {
                    x_dbl.data[2u * i]      = x_sol[i].real;
                    x_dbl.data[2u * i + 1u] = x_sol[i].imag;
                }
            } else {
                for (std::size_t i = 0; i < dim; ++i) {
                    x_dbl.data[i] = x_sol[i].real;
                }
            }
        } else {
            if (!ecalc::write_complex_ary_1d_inplace(args, argc, 3, x_sol)) {
                *args[5].m_pDouble = 0.0;
                ecalc::set_bool_result(result, false);
                return;
            }
        }

        *args[5].m_pDouble = det;
        ecalc::set_bool_result(result, true);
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
        .m_szExplain = "二维数组。行表示方程的系数，列表示x变量的系数",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::local_type(0),
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::ReceiveArrayData,
    },
    {
        .m_szName = "y向量",
        .m_szExplain = "列数和第一个参数一样的一维数组",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::local_type(0),
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::ReceiveArrayData,
    },
    {
        .m_szName = "x变量解",
        .m_szExplain = "列数和第一个参数一样的一维数组，它是保存复数x变量的解向量- [1]表示值x0,[2]表示值x1,依次类推",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::sdt_double,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::ReceiveArrayData,
    },
    {
        .m_szName = "x变量系数逆阵",
        .m_szExplain = "行列数和第一个参数一样的二维数组，它保存x变量系数矩阵的逆阵",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::local_type(0),
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::ReceiveArrayData,
    },
    {
        .m_szName = "x矩阵行列式",
        .m_szExplain = "返回x变量系数矩阵的总行列式",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::sdt_double,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::ReceiveVar,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "复数线性方程组",
    .m_szEgName = "ComplexGaussJordan",
    .m_szExplain = "本函数采用Gauss - Jordan方法求解复型线性方程系统。函数使用了一种把N个复数方程转换成2N个实数方法的算法，再利用标准GaussJordan函数求解这个新的方程组，产生2N个解。然后，实数解向量被转换回N个复数解矢量，原始复数系数矩阵的逆也返回给用户。返回的行列是一实值，它是临时的2N个方程组的行列式。这个行列式可用来确定这个函数是否可收敛到一个精确解",
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::Hidden | static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux)),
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

EDK_DEFINE_NAMED_RAW_CMD(eCalc, 34, ecalc_fnComplexGaussJordan,
    implement, command)
