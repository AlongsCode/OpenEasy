#include "../library.hpp"
#include "../ecalc_unlnum.hpp"

// 命令 98「求次方」
// 所属类 edk_lib::ecalc::UnlNum

namespace {
void implement(
    abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    const auto* a = ecalc::box_get<ecalc::UnlNum>(args, argc, 0);
    const auto* b = ecalc::box_get<ecalc::UnlNum>(args, argc, 1);
    ecalc::return_unlnum_safe(result, [&] {
        return (a && b) ? a->pow(*b) : ecalc::UnlNum::zero();
    });
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "次方数",
        .m_szExplain = "该参数指定对欲求次方数值的运算指数",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::local_type(9),
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "求次方",
    .m_szEgName = "Pow",
    .m_szExplain = "计算并返回本对象的指定次方",
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::Hidden | static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux)),
    .m_dtRetValType = abi::local_type(9),
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_shtBitmapIndex = 0,
    .m_shtBitmapCount = 0,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(eCalc, 98, ecalc_fnUnlNumPow,
    implement, command)
