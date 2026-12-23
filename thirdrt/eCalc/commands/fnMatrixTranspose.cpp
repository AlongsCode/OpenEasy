#include "../library.hpp"
#include "../ecalc_linalg.hpp"

// 命令 19「矩阵转置」

namespace {
void implement(
    abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) {
    ecalc::Array2DView a{};
    if (!ecalc::get_double_ary_2d(args, argc, 1, a)) {
        ecalc::return_empty_1d_double_ary(result);
        return;
    }
    double* out_data = nullptr;
    void* out_ary = ecalc::alloc_double_ary_2d(a.cols, a.rows, &out_data);
    if (!out_ary || !out_data) {
        ecalc::return_empty_1d_double_ary(result);
        return;
    }
    ecalc::mat_transpose(a.data, a.rows, a.cols, out_data);
    if (result) {
        *result = {};
        result->m_pAryData = out_ary;
    } else {
        ecalc::free_ary(abi::sdt_double, out_ary);
    }
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "实数矩阵",
        .m_szExplain = "该参数提供将被转置的矩阵",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::sdt_double,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::ReceiveArrayData,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "矩阵转置",
    .m_szEgName = "MatrixTranspose",
    .m_szExplain = "计算矩阵的转置,如果参数错误或者计算失败，本方法将返回一个1维宽度为1的数组",
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::ReturnArray | static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux)),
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

EDK_DEFINE_NAMED_RAW_CMD(eCalc, 19, ecalc_fnMatrixTranspose,
    implement, command)
