#include "../library.hpp"
#include "../ecalc_analysis.hpp"

// 命令 31「一阶微分方程」

namespace {
void implement(
    abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) {
    if (argc < 9 || !args) {
        ecalc::set_bool_result(result, false);
        return;
    }

    const double x0 = ecalc::req_double_arg(args, argc, 1, 0.0);
    const double y0 = ecalc::req_double_arg(args, argc, 2, 0.0);
    const double xtarget = ecalc::req_double_arg(args, argc, 3, 0.0);
    const double et = ecalc::req_double_arg(args, argc, 4, 0.0);
    const double h0 = ecalc::req_double_arg(args, argc, 5, 0.0);
    const double hmin = ecalc::req_double_arg(args, argc, 6, 0.0);

    if (!(hmin > 0.0)) {
        ecalc::write_out_bool(args, argc, 8, false);
        ecalc::set_bool_result(result, false);
        return;
    }

    double yest = y0;
    bool status = false;
    ecalc::runge_kutta_solve(x0, y0, xtarget, et, h0, hmin, yest, status);

    ecalc::write_out_double(args, argc, 7, yest);
    ecalc::write_out_bool(args, argc, 8, status);
    ecalc::set_bool_result(result, status);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "x已知值",
        .m_szExplain = "包含x的已知值",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::sdt_double,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "y已知值",
        .m_szExplain = "包含y的已知值",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::sdt_double,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "要求解的x",
        .m_szExplain = "包含要求解的x的值",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::sdt_double,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "允许误差",
        .m_szExplain = "保存允许误差，若误差估计小于 (et * h) / 32，则步长(后一个参数)在函数中使用时加倍，若误差估计大于 (本参数 * 步长)时，则步长减半",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::sdt_double,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "初始步长",
        .m_szExplain = "包含用从已知x值迭代到x的初始步长",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::sdt_double,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "最小步长",
        .m_szExplain = "包含最小步长(若步长小于本参数，则函数退出)，本参数必须为大于0的数",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::sdt_double,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "y的估值",
        .m_szExplain = "返回y的估值",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::sdt_double,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::ReceiveVar,
    },
    {
        .m_szName = "状态",
        .m_szExplain = "若x值已被求解，则返回真；若在解出步长前已小于最小步长，则返回假",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::sdt_bool,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::ReceiveVar,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "一阶微分方程",
    .m_szEgName = "RungeKutta",
    .m_szExplain = "求解形式如下的一阶微分方程y' = f(x,y)",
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

EDK_DEFINE_NAMED_RAW_CMD(eCalc, 31, ecalc_fnCalculousIntegrateRungeKutta,
    implement, command)
