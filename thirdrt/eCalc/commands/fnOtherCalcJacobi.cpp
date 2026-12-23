#include "../library.hpp"
#include "../ecalc_special.hpp"

// 命令 60「求雅各比方程」

namespace {
void implement(
    abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) {
    const std::int32_t n = ecalc::special_req_int_arg(args, argc, 1);
    const double a = ecalc::special_req_double_arg(args, argc, 2);
    const double b = ecalc::special_req_double_arg(args, argc, 3);
    const double x = ecalc::special_req_double_arg(args, argc, 4);
    std::int32_t err = 0;
    const double val = ecalc::calc_jacobi(n, a, b, x, err);
    ecalc::write_out_int(args, argc, 5, err);
    ecalc::set_double_result(result, val);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "n",
        .m_szExplain = "本参数为指定多项式的次数的整数，必须大于0",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "a",
        .m_szExplain = "本参数为任一大于-1的数",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::sdt_double,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "b",
        .m_szExplain = "本参数为任一大于-1的数",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::sdt_double,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "x",
        .m_szExplain = "本参数为任一浮点参数",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::sdt_double,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "错误码",
        .m_szExplain = "可为以下常量之一：0、#无错误；1、#参数必须是一个不为0的数字；2、#参数不能为负数；3、#多项式序号必须大于0；4、#参数必须大于-1",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::ReceiveVar,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "求雅各比方程",
    .m_szEgName = "Jacobi",
    .m_szExplain = "求解雅各比方程。由于雅各比方程中包含特殊符号，因此方程原型无法在此显示，对此表示抱歉",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux)),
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

EDK_DEFINE_NAMED_RAW_CMD(eCalc, 60, ecalc_fnOtherCalcJacobi,
    implement, command)
