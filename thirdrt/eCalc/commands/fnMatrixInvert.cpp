#include "../library.hpp"
#include "../ecalc_linalg.hpp"

// 命令 17「实矩阵逆」

namespace {
void implement(
    abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) {
    ecalc::Array2DView a{};
    if (!ecalc::get_double_ary_2d(args, argc, 1, a) || a.rows != a.cols) {
        ecalc::return_empty_1d_double_ary(result);
        return;
    }

    // Matches original `_ecalc_fnMatrixInvert`: if optional arg 2 is provided, zero it.
    if (argc > 2 && args[2].m_dtDataType != abi::sdt_null && args[2].m_pDouble) {
        *args[2].m_pDouble = 0.0;
    }

    try {
        const auto dim = static_cast<std::size_t>(a.rows);
        if (dim > ((std::numeric_limits<std::size_t>::max)() / sizeof(double)) / dim) {
            ecalc::return_empty_1d_double_ary(result);
            return;
        }
        const std::size_t total = dim * dim;
        std::vector<double> work(a.data, a.data + total);
        if (!ecalc::mat_invert_inplace(work.data(), a.rows)) {
            ecalc::return_empty_1d_double_ary(result);
            return;
        }
        double* out_data = nullptr;
        void* out_ary = ecalc::alloc_double_ary_2d(a.rows, a.cols, &out_data);
        if (!out_ary || !out_data) {
            ecalc::return_empty_1d_double_ary(result);
            return;
        }
        std::memcpy(out_data, work.data(), total * sizeof(double));
        if (result) {
            *result = {};
            result->m_pAryData = out_ary;
        } else {
            ecalc::free_ary(abi::sdt_double, out_ary);
        }
    } catch (...) {
        ecalc::return_empty_1d_double_ary(result);
    }
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "实数矩阵",
        .m_szExplain = "该实数矩阵必须是一个正方型矩阵",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::sdt_double,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::ReceiveArrayData,
    },
    {
        .m_szName = "保留参数",
        .m_szExplain = "",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::sdt_double,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty | abi::ArgState::ReceiveVar,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "实矩阵逆",
    .m_szEgName = "MatrixInvert",
    .m_szExplain = "计算一个实矩阵的逆。如果参数错误或者计算失败，本方法将返回一个大小为 1 的一维数组。不是所有矩阵都有逆矩阵。",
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

EDK_DEFINE_NAMED_RAW_CMD(eCalc, 17, ecalc_fnMatrixInvert,
    implement, command)
