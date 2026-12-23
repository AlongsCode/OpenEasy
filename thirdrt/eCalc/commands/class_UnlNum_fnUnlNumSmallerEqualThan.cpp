#include "../library.hpp"
#include "../ecalc_unlnum.hpp"

// 命令 89「小于等于」
// 所属类 edk_lib::ecalc::UnlNum

namespace {
void implement(
    abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) {
    const auto* a = ecalc::box_get<ecalc::UnlNum>(args, argc, 0);
    const auto* b = ecalc::box_get<ecalc::UnlNum>(args, argc, 1);
    ecalc::set_bool_result(result, a && b && (*a <= *b));
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "比较数据",
        .m_szExplain = "本参数提供待和本大数数据比较的大数",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::local_type(9),
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "小于等于",
    .m_szEgName = "SmallerEqualThan",
    .m_szExplain = "判断本对象是否小于等于指定对象。如小于等于，则返回真；否则，返回假",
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

EDK_DEFINE_NAMED_RAW_CMD(eCalc, 89, ecalc_fnUnlNumSmallerEqualThan,
    implement, command)
