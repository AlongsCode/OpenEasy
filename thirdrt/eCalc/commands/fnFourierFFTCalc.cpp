#include "../library.hpp"
#include "../ecalc_linalg.hpp"

// 命令 24「求傅立叶变换」

namespace {
void implement(
    abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) {
    ecalc::Array1DView xr{};
    ecalc::Array1DView yi{};
    const std::int32_t nd = ecalc::read_req_int(args, argc, 3);
    if (argc < 4 ||
        !ecalc::get_double_ary_1d(args, argc, 1, xr) ||
        !ecalc::get_double_ary_1d(args, argc, 2, yi) ||
        nd < 1 || nd > ecalc::kFftMax1D ||
        xr.count < nd || yi.count < nd ||
        !ecalc::is_pow2(nd)) {
        ecalc::set_bool_result(result, false);
        return;
    }

    try {
        ecalc::fft_1d(xr.data, yi.data, nd, false);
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
        .m_szExplain = "该参数是维数为\"数据点数\"的向量。假设本参数是xr[维数]数组，抽样数据集的实值包含从xr[1]起始的数组xr中。它返回数组xr中FFT调和函数的余弦系数。其中,xr[1]保存了DC分量,xr[2]保存了第1个谐波,xr[3]保存了第2个谐波，依次类推。系数与采样数据集中数据点的个数有关。对每一调和项a(i) * cos(...)的实际余弦函数用numdat / 2 除",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::sdt_double,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::ReceiveArrayData,
    },
    {
        .m_szName = "数据集虚值",
        .m_szExplain = "该参数是维数为\"数据点数\"的向量，数据集的假设本参数是yi[维数]数组虚值包含从yi[1]起始的yi中。它返回yi中FFT调和函数的正弦系数 - 其中yi[2]保存第1个谐波，yi[3]保存了第2个谐波，依次类推。系数与采样数据集中数据点个数有关。对调和项a(i)sin(...)的实际正弦系数用numdat / 2 除",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::sdt_double,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::ReceiveArrayData,
    },
    {
        .m_szName = "数据点数",
        .m_szExplain = "包含了在前两个参数中数据点的个数",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "求傅立叶变换",
    .m_szEgName = "FFTCalc",
    .m_szExplain = "采用快速Fourier变换技术(FFT)计算由N个等距样本组成的数据集的Fourier变换。特别说明：1.数据点的个数必须是2的幂，例如32,64,128......,最大为81922.为了保存内存，第一个参数和第二个参数用于输入和输出（记住：在内存中浮点数占4个字节，双精度数占8个字节，因此一个1024个元素的向量要求4K - 8K的字节!)。如果你想保存原始数据，则把他拷贝到另一个向量中。3.把调和转换成频率:为了确定一个波形的主要频率成分，通常需要在一个调和信号上运行FFT。为了从调和数据中计算频率，你需对原始数据集知道样本频率(或两个样本间的周期)。谐波频率可用下述公式计算：频率 = (谐波下标) / (nd_数据点个数 * 样本周期)",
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

EDK_DEFINE_NAMED_RAW_CMD(eCalc, 24, ecalc_fnFourierFFTCalc,
    implement, command)
