#include "../components.hpp"

// 命令 1「是否打开」

namespace {
void implement(abi::mdata_inf* result, int argc, abi::mdata_inf* args) {
    support_components::execute(1, result, argc, args);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "类型",
        .m_szExplain = "0、#音量；1、#静音； 其他值、#全部",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 2,
        .m_dwState = abi::ArgState::HasDefaultValue,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "是否打开",
    .m_szEgName = "IsOpen",
    .m_szExplain = "判断音量控制或静音控制是否打开，如打开返回真,否则返回假",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_bool,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(eMMedia, 1, emmedia_fnVolumeIsOpen,
    implement, command)
