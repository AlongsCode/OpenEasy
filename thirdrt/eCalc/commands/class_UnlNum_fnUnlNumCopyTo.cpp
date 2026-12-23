#include "../library.hpp"
#include "../ecalc_unlnum.hpp"

// 命令 81「复制到」
// 所属类 edk_lib::ecalc::UnlNum

namespace {
void implement(
    abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    try {
        const auto* src = ecalc::box_get<ecalc::UnlNum>(args, argc, 0);
        auto* dst = ecalc::box_ensure<ecalc::UnlNum>(args, argc, 1);
        if (!src || !dst) {
            ecalc::set_bool_result(result, false);
            return;
        }
        if (dst != src) {
            *dst = *src;
        }
        ecalc::set_bool_result(result, true);
    } catch (const std::exception& e) {
        edk::host::report_error(e.what());
        ecalc::set_bool_result(result, false);
    } catch (...) {
        edk::host::report_error("unhandled C++ exception in eCalc UnlNum CopyTo");
        ecalc::set_bool_result(result, false);
    }
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "目标大数",
        .m_szExplain = "要复制到的目标大数",
        .m_shtBitmapIndex = 0,
        .m_shtBitmapCount = 0,
        .m_dtType = abi::local_type(9),
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "复制到",
    .m_szEgName = "CopyTo",
    .m_szExplain = "复制当前数据到另一个目标存储大数的对象中，目标大数以前所存储的数据将被舍弃",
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

EDK_DEFINE_NAMED_RAW_CMD(eCalc, 81, ecalc_fnUnlNumCopyTo,
    implement, command)
