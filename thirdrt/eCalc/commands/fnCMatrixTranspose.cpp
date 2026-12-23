#include "../library.hpp"
#include "../ecalc_linalg.hpp"

// 命令 20「复矩阵转置」（隐藏）

namespace {
void implement(
    abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) {
    try {
        std::int32_t rows = 0, cols = 0;
        std::vector<ecalc::Complex> a;
        if (!ecalc::read_complex_ary_2d(args, argc, 1, rows, cols, a)) {
            ecalc::return_empty_1d_complex_ary(result);
            return;
        }
        std::vector<ecalc::Complex> out(a.size());
        ecalc::cmat_transpose(a.data(), rows, cols, out.data());
        void* out_ary = ecalc::alloc_complex_ary_2d(cols, rows, out);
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
        ecalc::return_empty_1d_complex_ary(result);
    }
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "复数矩阵",
        .m_szExplain = "该参数提供将被转置的复数矩阵",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::local_type(0),
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::ReceiveArrayData,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "复矩阵转置",
    .m_szEgName = "CMatrixTranspose",
    .m_szExplain = "计算一个复矩阵的转置",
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

EDK_DEFINE_NAMED_RAW_CMD(eCalc, 20, ecalc_fnCMatrixTranspose,
    implement, command)
