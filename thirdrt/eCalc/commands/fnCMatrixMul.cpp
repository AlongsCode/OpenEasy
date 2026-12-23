#include "../library.hpp"
#include "../ecalc_linalg.hpp"

// 命令 14「复矩阵相乘」（隐藏）

namespace {
void implement(
    abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) {
    try {
        std::int32_t ra = 0, ca = 0, rb = 0, cb = 0;
        std::vector<ecalc::Complex> a;
        std::vector<ecalc::Complex> b;
        if (!ecalc::read_complex_ary_2d(args, argc, 1, ra, ca, a) ||
            !ecalc::read_complex_ary_2d(args, argc, 2, rb, cb, b) ||
            ca != rb || ra < 1 || cb < 1 ||
            static_cast<std::size_t>(ra) >
                ((std::numeric_limits<std::size_t>::max)() / sizeof(ecalc::Complex)) /
                static_cast<std::size_t>(cb)) {
            ecalc::return_empty_1d_complex_ary(result);
            return;
        }
        std::vector<ecalc::Complex> out(
            static_cast<std::size_t>(ra) * static_cast<std::size_t>(cb));
        ecalc::cmat_mul(a.data(), b.data(), ra, ca, cb, out.data());
        void* out_ary = ecalc::alloc_complex_ary_2d(ra, cb, out);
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
        .m_szName = "复数矩阵1",
        .m_szExplain = "参与运算的复数矩阵1",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::local_type(0),
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::ReceiveArrayData,
    },
    {
        .m_szName = "复数矩阵2",
        .m_szExplain = "参与运算的复数矩阵2",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::local_type(0),
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::ReceiveArrayData,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "复矩阵相乘",
    .m_szEgName = "CMatrixMul",
    .m_szExplain = "计算两个复矩阵的乘积，注意：必须保证矩阵1的列数等于矩阵2的行数，如果参数错误或者计算失败，本方法将返回一个1维宽度为1的数组",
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

EDK_DEFINE_NAMED_RAW_CMD(eCalc, 14, ecalc_fnCMatrixMul,
    implement, command)
