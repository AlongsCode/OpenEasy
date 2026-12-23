#include "../library.hpp"
#include "../ecalc_unlnum.hpp"

// 命令 108「求余切」
// 所属类 edk_lib::ecalc::UnlNum

namespace {
void implement(
    abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    const auto* a = ecalc::box_get<ecalc::UnlNum>(args, argc, 0);
    const std::int32_t prec = ecalc::get_int_arg(args, argc, 1, 3);
    ecalc::return_unlnum_safe(result, [&] {
        return (a && prec >= 0) ? a->cot_deg(prec) : ecalc::UnlNum::zero();
    });
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "计算精度",
        .m_szExplain = "指明计算精度，注意：该精度为计算中的除法精度",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::sdt_int,
        .m_nDefault = 3,
        .m_dwState = abi::ArgState::HasDefaultValue,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "求余切",
    .m_szEgName = "Atn",
    .m_szExplain = "反回本对象的余切值， 目前支持计算整数的余切值，小数部分将被忽略",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux)),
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

EDK_DEFINE_NAMED_RAW_CMD(eCalc, 108, ecalc_fnUnlNumATan,
    implement, command)
