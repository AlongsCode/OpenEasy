#include "../library.hpp"
#include "../ecalc_analysis.hpp"

// 命令 32「统计数据概要」

namespace {
void implement(
    abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) {
    if (argc != 11 || !args) {
        ecalc::set_bool_result(result, false);
        return;
    }

    ecalc::Array2DView raw{};
    if (!ecalc::get_double_ary_2d(args, argc, 1, raw)) {
        ecalc::set_bool_result(result, false);
        return;
    }

    ecalc::Array1DView out[9]{};
    for (std::int32_t i = 0; i < 9; ++i) {
        if (!ecalc::get_double_ary_1d(args, argc, 2 + i, out[i])
            || out[i].count != raw.rows) {
            ecalc::set_bool_result(result, false);
            return;
        }
    }

    bool ok = false;
    try {
        ok = ecalc::summary_stats_compute(
            raw,
            out[0].data, out[1].data, out[2].data,
            out[3].data, out[4].data, out[5].data,
            out[6].data, out[7].data, out[8].data);
    } catch (...) {
        ok = false;
    }

    ecalc::set_bool_result(result, ok);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "原数据",
        .m_szExplain = "必须是二维数组",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::sdt_double,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::ReceiveArrayData,
    },
    {
        .m_szName = "最小值",
        .m_szExplain = "该参数为宽度和\"原数据\"高度一样的一维数组，它返回\"原数据\"中每一列数据的最小值",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::sdt_double,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::ReceiveArrayData,
    },
    {
        .m_szName = "最大值",
        .m_szExplain = "该参数为宽度和\"原数据\"高度一样的一维数组，它返回\"原数据\"中每一列数据的最大值",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::sdt_double,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::ReceiveArrayData,
    },
    {
        .m_szName = "范围值",
        .m_szExplain = "该参数为宽度和\"原数据\"高度一样的一维数组，它返回\"原数据\"中每一列数据的最大值和最小值的差",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::sdt_double,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::ReceiveArrayData,
    },
    {
        .m_szName = "总和",
        .m_szExplain = "该参数为宽度和\"原数据\"高度一样的一维数组，它返回\"原数据\"中每一列数据的和",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::sdt_double,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::ReceiveArrayData,
    },
    {
        .m_szName = "平均值",
        .m_szExplain = "该参数为宽度和\"原数据\"高度一样的一维数组，它返回\"原数据\"中每一列数据的平均值",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::sdt_double,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::ReceiveArrayData,
    },
    {
        .m_szName = "方差值",
        .m_szExplain = "该参数为宽度和\"原数据\"高度一样的一维数组，它返回\"原数据\"中每一列数据的方差值",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::sdt_double,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::ReceiveArrayData,
    },
    {
        .m_szName = "标准偏差值",
        .m_szExplain = "该参数为宽度和\"原数据\"高度一样的一维数组，它返回\"原数据\"中每一列数据的标准偏差值",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::sdt_double,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::ReceiveArrayData,
    },
    {
        .m_szName = "标准误差",
        .m_szExplain = "该参数为宽度和\"原数据\"高度一样的一维数组，它返回\"原数据\"中每一列数据平均值的标准误差",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::sdt_double,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::ReceiveArrayData,
    },
    {
        .m_szName = "众数值",
        .m_szExplain = "该参数为宽度和\"原数据\"高度一样的一维数组，它返回\"原数据\"中每一列数据的众数值",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::sdt_double,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::ReceiveArrayData,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "统计数据概要",
    .m_szEgName = "SummaryStats",
    .m_szExplain = "对数据集的每一列计算概要统计 - 最大值、最小值、范围、总和、平均值、方差、标准偏差、众数和平均值的标准误差",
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

EDK_DEFINE_NAMED_RAW_CMD(eCalc, 32, ecalc_fnSummaryStats,
    implement, command)
