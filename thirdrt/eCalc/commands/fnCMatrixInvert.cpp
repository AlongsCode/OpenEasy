#include "../library.hpp"
#include "../ecalc_linalg.hpp"

// 命令 18「复矩阵逆」（隐藏）

namespace {
void implement(
    abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) {
    try {
        std::int32_t rows = 0, cols = 0;
        std::vector<ecalc::Complex> a;
        if (!ecalc::read_complex_ary_2d(args, argc, 1, rows, cols, a) || rows != cols) {
            ecalc::write_out_double(args, argc, 2, 0.0);
            ecalc::return_empty_1d_complex_ary(result);
            return;
        }
        double det = 0.0;
        std::vector<ecalc::Complex> inv(a.size());
        if (!ecalc::cmat_invert(a.data(), rows, det, inv.data())) {
            ecalc::write_out_double(args, argc, 2, 0.0);
            ecalc::return_empty_1d_complex_ary(result);
            return;
        }
        ecalc::write_out_double(args, argc, 2, det);
        void* out_ary = ecalc::alloc_complex_ary_2d(rows, cols, inv);
        if (!out_ary) {
            ecalc::return_empty_1d_complex_ary(result);
            return;
        }
        if (result) {
            *result = {};
            result->m_pAryData = out_ary;
        } else {
            ecalc::free_ary(abi::local_type(0), out_ary);
        }
    } catch (...) {
        ecalc::write_out_double(args, argc, 2, 0.0);
        ecalc::return_empty_1d_complex_ary(result);
    }
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "复数矩阵",
        .m_szExplain = "该复数矩阵必须是一个正方型矩阵",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::local_type(0),
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::ReceiveArrayData,
    },
    {
        .m_szName = "行列式",
        .m_szExplain = "",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::sdt_double,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::ReceiveVar,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "复矩阵逆",
    .m_szEgName = "CMatrixInvert",
    .m_szExplain = "计算复矩阵的逆阵。采用的算法是把N x N复矩阵转换成2N x 2N的实数矩阵。标准Gauss Jordan函数被用于计算2N x 2N数组的逆。这个数组的逆又被变换回所要求的复数逆数组",
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::Hidden | abi::CommandState::ReturnArray | static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux)),
    .m_dtRetValType = abi::local_type(0),
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_shtBitmapIndex = 0,
    .m_shtBitmapCount = 0,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(eCalc, 18, ecalc_fnCMatrixInvert,
    implement, command)
