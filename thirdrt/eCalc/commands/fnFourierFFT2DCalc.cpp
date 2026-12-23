#include "../library.hpp"
#include "../ecalc_linalg.hpp"

// 命令 27「二维傅立叶变换」

namespace {
void implement(
    abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) {
    ecalc::Array2DView xr{};
    ecalc::Array2DView yi{};
    if (argc < 4 ||
        !ecalc::get_double_ary_2d(args, argc, 1, xr) ||
        !ecalc::get_double_ary_2d(args, argc, 2, yi) ||
        xr.rows != yi.rows || xr.cols != yi.cols ||
        !ecalc::is_pow2(xr.rows) || !ecalc::is_pow2(xr.cols)) {
        ecalc::set_bool_result(result, false);
        return;
    }

    const bool inverse = ecalc::read_req_bool(args, argc, 3);
    try {
        ecalc::fft_2d(xr.data, yi.data, xr.rows, xr.cols, inverse);
        ecalc::set_bool_result(result, true);
    } catch (...) {
        ecalc::set_bool_result(result, false);
    }
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "数据集实值",
        .m_szExplain = "该参数为二维数组，它包含了从数组起始数据中的抽样数据的实值，并返回FFT调和函数的余弦系数",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::sdt_double,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::ReceiveArrayData,
    },
    {
        .m_szName = "数据集虚值",
        .m_szExplain = "该数组的维数、行列数是和前一个参数一样的数组，它包含了从数组起始到本数组中的抽样数据的虚值，并返回FFT调和系数的正弦余数",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::sdt_double,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::ReceiveArrayData,
    },
    {
        .m_szName = "标志",
        .m_szExplain = "真表示反变换，假表示正变换",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::sdt_bool,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "二维傅立叶变换",
    .m_szEgName = "FFT2DCalc",
    .m_szExplain = "采用快速Fourier变换技术(FFT)计算由C x R个等距样本组成的数据集的二维Fourier变换。特别说明：1.行和列(c和r)必须是2的幂，例如2,4,8......128。2.为了保存内存，两个参数数组均被用于输入和输出(记住：在内存中浮点数占4字节，双精度数占8字节，因此，一个有1024个元素的向量要求4K~8K字节!)。如果你想要保留原始数据，把它拷贝到另一个变量中。3.二维FFT占用很多内存。",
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

EDK_DEFINE_NAMED_RAW_CMD(eCalc, 27, ecalc_fnFourierFFT2DCalc,
    implement, command)
