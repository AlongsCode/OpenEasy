#include "../library.hpp"
#include "../ecalc_linalg.hpp"

// 命令 28「求能谱周期图」

namespace {
void implement(
    abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) {
    ecalc::Array1DView xr{};
    ecalc::Array1DView yi{};
    if (argc < 4 ||
        !ecalc::get_double_ary_1d(args, argc, 1, xr) ||
        !ecalc::get_double_ary_1d(args, argc, 2, yi) ||
        xr.count != yi.count ||
        !ecalc::is_pow2(xr.count)) {
        ecalc::set_bool_result(result, false);
        return;
    }

    const double dt = ecalc::read_req_double(args, argc, 3);
    try {
        ecalc::power_spectrum_calc(xr.data, yi.data, xr.count, dt);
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
        .m_szExplain = "一维数组向量，假设本参数为xr[维数]数组，它包含xr中从xr[1]处起始的抽样数据的实值，并返回原始数据(从xr[1]到xr[numdat/2] - 1的有效数据)的能谱",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::sdt_double,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::ReceiveArrayData,
    },
    {
        .m_szName = "数据集虚值",
        .m_szExplain = "该数组的维数、行列数是和前一个参数一样的数组，假设该参数为yi[维数]数组，它包含从yi中yi[0]起始的抽样数据的虚值，并返回能谱调和函数(从yi[1]到yi[numdat/2] - 1的有效数据)的频率值",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::sdt_double,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::ReceiveArrayData,
    },
    {
        .m_szName = "时间间隔",
        .m_szExplain = "包含了前两个参数数据集中样本之间的时间间隔",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::sdt_double,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "求能谱周期图",
    .m_szEgName = "PowerSpectrumCalc",
    .m_szExplain = "计算抽样数据集的能谱周期图。返回每个频率箱的能谱密度，以及每个频率箱的精确频率(以Hz为单位)。特别说明：1.数据点的个数必须是2的幂，例如：32,64,128......,最大为8192。2.为保存内存。两个数组参数均被用于输入和输出。如果你想保留原始数据，则应把它拷贝到另一个变量中",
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

EDK_DEFINE_NAMED_RAW_CMD(eCalc, 28, ecalc_fnFourierPowerSpectrumCalc,
    implement, command)
