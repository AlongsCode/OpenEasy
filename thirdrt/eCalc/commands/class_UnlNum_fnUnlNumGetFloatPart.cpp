#include "../library.hpp"
#include "../ecalc_unlnum.hpp"

// 命令 91「取小数」
// 所属类 edk_lib::ecalc::UnlNum

namespace {
void implement(
    abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    const auto* a = ecalc::box_get<ecalc::UnlNum>(args, argc, 0);
    ecalc::return_unlnum_safe(result, [&] {
        return a ? a->float_part() : ecalc::UnlNum::zero();
    });
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "取小数",
    .m_szEgName = "GetFloatPart",
    .m_szExplain = "获取本对象的小数部分，整数部分将被忽略， 注意：返回数据的符号和原数据一致",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux)),
    .m_dtRetValType = abi::local_type(9),
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_shtBitmapIndex = 0,
    .m_shtBitmapCount = 0,
    .m_nArgCount = 0,
    .m_pBeginArgInfo = nullptr,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(eCalc, 91, ecalc_fnUnlNumGetFloatPart,
    implement, command)
