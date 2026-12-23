#include "../library.hpp"
#include "../ecalc_linalg.hpp"

// 命令 26「窗口傅立叶」

namespace {
void implement(
    abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) {
    ecalc::Array1DView xr{};
    ecalc::Array1DView yi{};
    const std::int32_t nd = ecalc::read_req_int(args, argc, 3);
    const std::int32_t wtype = ecalc::read_req_int(args, argc, 4);
    if (argc < 5 ||
        !ecalc::get_double_ary_1d(args, argc, 1, xr) ||
        !ecalc::get_double_ary_1d(args, argc, 2, yi) ||
        nd < 1 || nd > ecalc::kFftMax1D ||
        xr.count < nd || yi.count < nd ||
        !ecalc::is_pow2(nd) ||
        wtype < 0 || wtype > 5) {
        ecalc::set_bool_result(result, false);
        return;
    }

    ecalc::window_fft_data(xr.data, yi.data, nd, wtype);
    ecalc::set_bool_result(result, true);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "数据集实值",
        .m_szExplain = "本参数是列数为\"数据点数\"的向量，假设本参数为xr[维数]数组，它包含了从xr[1]处起始的在xr中抽样数据集的实值，并返回带有窗口的xr值",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::sdt_double,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::ReceiveArrayData,
    },
    {
        .m_szName = "数据集虚值",
        .m_szExplain = "本参数是列数为\"数据点数\"的向量，假设本参数为yi[维数]数组，它包含了从yi[1]处起始的在yi中的抽样数据集的虚值，并返回带有窗口的yi值",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::sdt_double,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::ReceiveArrayData,
    },
    {
        .m_szName = "数据点数",
        .m_szExplain = "包含在前两个参数中的数据点个数",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "抽样数据窗口",
        .m_szExplain = "包含应用于抽样数据的窗口，为以下常量之一：0、#矩形Window；1、#Parzen Window2、#Hanning Window；3、#Welch Window；4、#Hamming Window；5、#Exact Blackman Window",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "窗口傅立叶",
    .m_szEgName = "WindowFFTData",
    .m_szExplain = "在谐波分析中使用窗口来减少与光谱泄露有关的不必要的影响，光谱泄露是抽样波形中不连续的结果。因为波形是对一有限时间长度的抽样，因此在波形的端点会产生不连续性。窗口是用于初始数据的加权函数，以减少与有限次观察区间有关的光谱泄露。窗口通常是用一个函数在样本区间中乘以数据，该函数在其中心处为1，在两个端点处为0。特别说明：1.数据点的个数必须是2的幂，即32,64,128......,最大为8192。2.为了保存内存，前两个方法参数均被用于输入和输出(记注：在内存中浮点数占4字节，双精度数占8字节，因此一个1024个元素的向量要求4k~8K字节！)。如果您想保留原始数据，请把它拷贝到另一个向量中",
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

EDK_DEFINE_NAMED_RAW_CMD(eCalc, 26, ecalc_fnFourierWindowFFTData,
    implement, command)
