#include "../library.hpp"
#include "../ecalc_unlnum.hpp"

// 命令 95「除」
// 所属类 edk_lib::ecalc::UnlNum

namespace {
void implement(
    abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    const auto* a = ecalc::box_get<ecalc::UnlNum>(args, argc, 0);
    const auto* b = ecalc::box_get<ecalc::UnlNum>(args, argc, 1);
    const std::int32_t prec = ecalc::get_int_arg(args, argc, 2, 1);
    ecalc::return_unlnum_safe(result, [&] {
        return (a && b && prec >= 0) ? a->div(*b, prec) : ecalc::UnlNum::zero();
    });
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "计算数据",
        .m_szExplain = "本参数提供待和本数据计算的大数数据",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::local_type(9),
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "除法精度",
        .m_szExplain = "本参数提供本除法运算结果的精度",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::sdt_int,
        .m_nDefault = 1,
        .m_dwState = abi::ArgState::HasDefaultValue,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "除",
    .m_szEgName = "Div",
    .m_szExplain = "将本对象与指定对象做除法运算，并返回运算后的结果",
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

EDK_DEFINE_NAMED_RAW_CMD(eCalc, 95, ecalc_fnUnlNumDiv,
    implement, command)
